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
static HWND hBtnPharmAll = NULL;
static HWND hBtnPharmOpen = NULL;
static ComPtr<ICoreWebView2Controller> webviewController;
static ComPtr<ICoreWebView2> webviewWindow;
static std::wstring pendingUrl;
static int currentAlarmIdx = -1;
static bool pharmacyMode = false;
static std::wstring statusMessage = L"Iniciando visor de mapas...";
static bool webviewReady = false;

#define ID_MAP_PHARM_ALL  1201
#define ID_MAP_PHARM_OPEN 1202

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
    RECT bounds;
    GetClientRect(hwnd, &bounds);
    int topOffset = pharmacyMode ? 42 : 0;

    if (hBtnPharmAll) ShowWindow(hBtnPharmAll, pharmacyMode ? SW_SHOW : SW_HIDE);
    if (hBtnPharmOpen) ShowWindow(hBtnPharmOpen, pharmacyMode ? SW_SHOW : SW_HIDE);

    if (webviewController && bounds.right > 0 && bounds.bottom > topOffset) {
        RECT webRect = { 0, topOffset, bounds.right, bounds.bottom };
        webviewController->put_Bounds(webRect);
        webviewController->put_IsVisible(TRUE);
    }
}

static void FocusNearestPharmacyOnPage() {
    if (!webviewWindow || !pharmacyMode) return;
    // Selecciona automáticamente el primer resultado (farmacia más cercana) para centrar el mapa en ella
    const wchar_t* js = LR"(
        (function() {
            const firstResult = document.querySelector('a.hfpxzc') || document.querySelector('div[role="article"] a');
            if (firstResult) {
                firstResult.click();
            }
        })();
    )";
    webviewWindow->ExecuteScript(js, nullptr);
}

static void ExtractTransitDurationFromPage(HWND hwnd) {
    if (!webviewWindow || currentAlarmIdx < 0) return;

    const wchar_t* js = LR"(
        (function() {
            const text = document.body.innerText || '';
            const m = text.match(/(?:(\d+)\s*h(?:\s*(\d+)\s*min)?|(\d+)\s*min)/i);
            if (!m) return -1;
            if (m[1]) {
                const hrs = parseInt(m[1], 10) || 0;
                const mins = parseInt(m[2], 10) || 0;
                return hrs * 60 + mins;
            }
            return parseInt(m[3], 10) || -1;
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

                            webviewWindow->add_NavigationCompleted(
                                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [hwnd](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                        SetTimer(hwnd, 100, 2800, NULL);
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
    case WM_CREATE: {
        HFONT hFont = CreateFontW(17, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        hBtnPharmAll = CreateWindowW(L"BUTTON", L"Todas las farmacias cercanas",
            WS_CHILD, 12, 6, 235, 30, hwnd, (HMENU)ID_MAP_PHARM_ALL, NULL, NULL);
        SendMessageW(hBtnPharmAll, WM_SETFONT, (WPARAM)hFont, TRUE);

        hBtnPharmOpen = CreateWindowW(L"BUTTON", L"Solo farmacias ABIERTAS ahora",
            WS_CHILD, 258, 6, 255, 30, hwnd, (HMENU)ID_MAP_PHARM_OPEN, NULL, NULL);
        SendMessageW(hBtnPharmOpen, WM_SETFONT, (WPARAM)hFont, TRUE);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_MAP_PHARM_ALL) {
            OpenNearbyPharmacies(false);
        } else if (id == ID_MAP_PHARM_OPEN) {
            OpenNearbyPharmacies(true);
        }
        break;
    }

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
            if (pharmacyMode) {
                FocusNearestPharmacyOnPage();
            } else {
                ExtractTransitDurationFromPage(hwnd);
            }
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

void ShowMapWebView(HWND parent, const std::wstring& url, int alarmIndex, bool isPharmacySearch) {
    (void)parent;
    pendingUrl = url;
    currentAlarmIdx = alarmIndex;
    pharmacyMode = isPharmacySearch;

    const wchar_t* wndTitle = pharmacyMode
        ? L"Farmacias Cercanas - Google Maps"
        : L"Ruta en Transporte P\u00FAblico - Calculando tiempo...";

    if (!hMapWnd) {
        hMapWnd = CreateWindowExW(0, L"MapViewerWebViewClass", wndTitle,
            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 1040, 740,
            NULL, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMapWnd, SW_SHOW);
        UpdateWindow(hMapWnd);
        ResizeWebView(hMapWnd);
        InitWebView(hMapWnd);
    } else {
        SetWindowTextW(hMapWnd, wndTitle);
        ShowWindow(hMapWnd, SW_RESTORE);
        SetForegroundWindow(hMapWnd);
        ResizeWebView(hMapWnd);
        if (webviewWindow) {
            webviewWindow->Navigate(pendingUrl.c_str());
        }
    }
}