#include "map_viewer.h"
#include "WebView2.h"
#include <wrl.h>
#include <shlobj.h>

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

static void InitWebView(HWND hwnd) {
    std::wstring userData = GetWebViewUserDataFolder();

    CreateCoreWebView2EnvironmentWithOptions(nullptr, userData.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !env) return result;

                env->CreateCoreWebView2Controller(hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                            if (controller != nullptr) {
                                webviewController = controller;
                                webviewController->get_CoreWebView2(&webviewWindow);
                            }
                            if (webviewController) {
                                RECT bounds;
                                GetClientRect(hwnd, &bounds);
                                webviewController->put_Bounds(bounds);
                            }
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
    case WM_SIZE:
        if (webviewController != nullptr) {
            RECT bounds;
            GetClientRect(hwnd, &bounds);
            webviewController->put_Bounds(bounds);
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
    pendingUrl = url;
    if (!hMapWnd) {
        hMapWnd = CreateWindowExW(0, L"MapViewerWebViewClass", L"Ruta en Transporte P\u00FAblico - Google Maps",
            WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT, CW_USEDEFAULT, 1024, 720,
            parent, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMapWnd, SW_SHOW);
        InitWebView(hMapWnd);
    } else {
        ShowWindow(hMapWnd, SW_RESTORE);
        SetForegroundWindow(hMapWnd);
        if (webviewWindow) {
            webviewWindow->Navigate(pendingUrl.c_str());
        }
    }
}