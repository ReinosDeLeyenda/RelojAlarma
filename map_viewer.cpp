#include "map_viewer.h"
#include "WebView2.h"
#include <wrl.h>
#include <shlobj.h>
#include <cstdio>

using namespace Microsoft::WRL;

static HWND hMapWnd = NULL;
static ComPtr<ICoreWebView2Controller> webviewController;
static ComPtr<ICoreWebView2> webviewWindow;
static std::wstring pendingUrl;

static std::wstring GetWebViewUserDataFolder() {
    wchar_t path[ MAX_PATH ] = L"";
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, path))) {
        std::wstring dir(path);
        dir += L"\\RelojAlarmaWebView2";
        return dir;
    }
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
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring userData = GetWebViewUserDataFolder();

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, userData.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !env) {
                    wchar_t err[128] = {};
                    swprintf(err, 128, L"Error creando entorno WebView2 (0x%08X).\nAseg\u00FArate de tener Microsoft Edge WebView2 Runtime instalado.", result);
                    MessageBoxW(hwnd, err, L"Error WebView2", MB_OK | MB_ICONERROR);
                    return result;
                }

                env->CreateCoreWebView2Controller(hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(result) || !controller) {
                                wchar_t err[128] = {};
                                swprintf(err, 128, L"Error creando controlador WebView2 (0x%08X).", result);
                                MessageBoxW(hwnd, err, L"Error WebView2", MB_OK | MB_ICONERROR);
                                return result;
                            }
                            webviewController = controller;
                            webviewController->get_CoreWebView2(&webviewWindow);
                            ResizeWebView(hwnd);

                            if (webviewWindow && !pendingUrl.empty()) {
                                webviewWindow->Navigate(pendingUrl.c_str());
                            }
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());

    if (FAILED(hr)) {
        wchar_t err[128] = {};
        swprintf(err, 128, L"No se pudo iniciar WebView2 (0x%08X).", hr);
        MessageBoxW(hwnd, err, L"Error WebView2", MB_OK | MB_ICONERROR);
    }
}

static LRESULT CALLBACK MapWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_SIZE:
        ResizeWebView(hwnd);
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
        hMapWnd = CreateWindowExW(0, L"MapViewerWebViewClass", L"Ruta en Transporte P\u00FAblico - Google Maps",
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