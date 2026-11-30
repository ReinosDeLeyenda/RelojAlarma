#include "map_viewer.h"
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

static void InitWebView(HWND hwnd) {
    webviewReady = false;
    SetTimer(hwnd, 99, 8000, NULL);
    std::wstring userData = GetWebViewUserDataFolder();
    statusMessage = L"Conectando con WebView2...";
    InvalidateRect(hwnd, NULL, TRUE);

    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(L"--disable-gpu --disable-gpu-compositing");

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, userData.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !env) {
                    wchar_t err[160] = {};
                    swprintf(err, 160, L"Fallo Environment WebView2: 0x%08X", result);
                    statusMessage = err;
                    InvalidateRect(hwnd, NULL, TRUE);
                    return result;
                }

                env->CreateCoreWebView2Controller(hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(result) || !controller) {
                                wchar_t err[160] = {};
                                swprintf(err, 160, L"Fallo Controller WebView2: 0x%08X", result);
                                statusMessage = err;
                                InvalidateRect(hwnd, NULL, TRUE);
                                return result;
                            }
                            webviewReady = true;
                            KillTimer(hwnd, 99);
                            webviewController = controller;
                            webviewController->get_CoreWebView2(&webviewWindow);
                            ResizeWebView(hwnd);

                            if (webviewWindow && !pendingUrl.empty()) {
                                SetWindowTextW(hwnd, pendingUrl.c_str());
                                webviewWindow->Navigate(pendingUrl.c_str());
                            }
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());

    if (FAILED(hr)) {
        wchar_t err[160] = {};
        swprintf(err, 160, L"Error llamando a WebView2Loader: 0x%08X", hr);
        statusMessage = err;
        InvalidateRect(hwnd, NULL, TRUE);
    }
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
                statusMessage = L"WebView2 no respondi\u00F3. Abriendo en navegador...";
                InvalidateRect(hwnd, NULL, TRUE);
                ShellExecuteW(NULL, L"open", pendingUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);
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
    RegisterClassW(&wc);
}

void ShowMapWebView(HWND parent, const std::wstring& url) {
    (void)parent;
    pendingUrl = url;
    if (!hMapWnd) {
        hMapWnd = CreateWindowExW(0, L"MapViewerWebViewClass", pendingUrl.c_str(),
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
            SetWindowTextW(hMapWnd, pendingUrl.c_str());
            webviewWindow->Navigate(pendingUrl.c_str());
        }
    }
}