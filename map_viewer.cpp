#include "map_viewer.h"
#include "alarm_manager.h"
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#include <wrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <cstdio>

using namespace Microsoft::WRL;

static HWND hMapWnd = NULL;
static ComPtr<ICoreWebView2Controller> webviewController;
static ComPtr<ICoreWebView2> webviewWindow;
static std::wstring pendingUrl;
static int currentAlarmIdx = -1;
static std::wstring statusMessage = L"Iniciando visor de mapas...";
static bool webviewReady = false;

static std::wstring GetWebViewUserDataFolder() {
    wchar_t path[MAX_PATH] = L"";
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, path))) {
        std::wstring dir(path);
        dir += L"\\RelojAlarmaWebView2";
        CreateDirectoryW(dir.c_str(), NULL);
        return dir;
    }
    CreateDirectoryW(L"RelojAlarmaWebView2", NULL);
    return L"RelojAlarmaWebView2";
}

static void ResizeWebView(HWND hwnd) {
    if (webviewController) {
        RECT bounds;
        GetClientRect(hwnd, &bounds);
        if (bounds.right > 0 && bounds.bottom > 0) {
            webviewController->put_Bounds(bounds);
            webviewController->put_IsVisible(TRUE);
        }
    }
}

static void ExtractTransitDurationFromPage(HWND hwnd) {
    if (!webviewWindow || currentAlarmIdx < 0) return;

    // Script JS que busca el primer tiempo de trayecto en la lista de rutas de Google Maps (ej. "1 h 15 min" o "35 min")
    const wchar_t* js = LR"(
        (function() {
            const text = document.body.innerText || '';
            const m = text.match(/(?:(\d+)\s*h(?:\s*(\d+)\s*min)?|(\d+)\s*min)/i);
            if (!m) return -1;
            if (m) {
                const hrs = parseInt(m, 10) || 0;
                const mins = parseInt(m, 10) || 0;
                return hrs * 60 + mins;
            }
            return parseInt(m, 10) || -1;
        })();
    )";

    webviewWindow->ExecuteScript(js,
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [hwnd](HRESULT errorCode, LPCWSTR resultObjectAsJson) -> HRESULT {
                if (SUCCEEDED(errorCode) && resultObjectAsJson) {
                    int mins = _wtoi(resultObjectAsJson);
                    if (mins > 0 && mins < 600 && currentAlarmIdx >= 0) {
                        UpdateAlarmTravelTime(currentAlarmIdx, mins);
                        wchar_t title[256] = {};
                        swprintf(title, 256, L"Ruta Google Maps - Trayecto detectado: %d min", mins);
                        SetWindowTextW(hwnd, title);
                    }
                }
                return S_OK;
            }).Get());
}

static void InitWebView(HWND hwnd) {
    webviewReady = false;
    SetTimer(hwnd, 99, 8000, NULL);
    std::wstring userData = GetWebViewUserDataFolder();
    statusMessage = L"Conectando con WebView2...";
    InvalidateRect(hwnd, NULL, TRUE);

    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(L"--disable-gpu --disable-gpu-compositing");

    CreateCoreWebView2EnvironmentWithOptions(nullptr, userData.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !env) return result;

                env->CreateCoreWebView2Controller(hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(result) || !controller) return result;
                            webviewReady = true;
                            KillTimer(hwnd, 99);
                            webviewController = controller;
                            webviewController->get_CoreWebView2(&webviewWindow);
                            ResizeWebView(hwnd);

                            // Cuando termine de cargar la página, esperar 3s a que rendericen los horarios y extraer duración
                            webviewWindow->add_NavigationCompleted(
                                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [hwnd](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                        SetTimer(hwnd, 100, 3000, NULL);
                                        return S_OK;
                                    }).Get(), nullptr);

                            if (webviewWindow && !pendingUrl.empty()) {
                                webviewWindow->Navigate(pendingUrl.c_str());
                            }
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());
}

static LRESULT CALLBACK MapWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, (HBRUSH)(COLOR_WINDOW + 1));
        SetBkMode(hdc, TRANSPARENT);
        DrawTextW(hdc, statusMessage.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE:
        ResizeWebView(hwnd);
        return 0;

    case WM_TIMER:
        if (wParam == 99) {
            KillTimer(hwnd, 99);
            if (!webviewReady) {
                ShellExecuteW(NULL, L"open", pendingUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);
            }
        } else if (wParam == 100) {
            KillTimer(hwnd, 100);
            ExtractTransitDurationFromPage(hwnd);
        }
        return 0;

    case WM_CLOSE:
        if (webviewController) {
            webviewController->Close();
            webviewController = nullptr;
            webviewWindow = nullptr;
        }
        DestroyWindow(hwnd);
        hMapWnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void RegisterMapViewerClass(HINSTANCE hInstance) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = MapWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"MapViewerWebViewClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);
}

void ShowMapWebView(HWND parent, const std::wstring& url, int alarmIndex) {
    (void)parent;
    pendingUrl = url;
    currentAlarmIdx = alarmIndex;
    if (!hMapWnd) {
        hMapWnd = CreateWindowExW(0, L"MapViewerWebViewClass", L"Ruta en Transporte P\u00FAblico - Calculando tiempo...",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 1024, 720,
            NULL, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMapWnd, SW_SHOW);
        UpdateWindow(hMapWnd);
        InitWebView(hMapWnd);
    } else {
        ShowWindow(hMapWnd, SW_RESTORE);
        SetForegroundWindow(hMapWnd);
        ResizeWebView(hMapWnd);
        if (webviewWindow) {
            webviewWindow->Navigate(pendingUrl.c_str());
        }
    }
}