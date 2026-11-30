#include "options_window.h"
#include <fstream>
#include <string>

#pragma comment(lib, "advapi32.lib")

bool optStartMinimized = false;
bool optMinimizeToTray = true;

static HWND hOptWnd = NULL;
static HWND hChkAutoStart = NULL;
static HWND hChkStartMin = NULL;
static HWND hChkMinTray = NULL;

#define ID_OPT_AUTOSTART 801
#define ID_OPT_STARTMIN  802
#define ID_OPT_MINTRAY   803
#define ID_OPT_SAVE      804

static const wchar_t* REG_RUN_PATH = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* REG_APP_NAME = L"RelojAlarmaDigital";

static std::wstring GetExeFullPath() {
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, path, MAX_PATH);
    return std::wstring(path);
}

static std::wstring GetOptionsFilePath() {
    std::wstring p = GetExeFullPath();
    size_t pos = p.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? (p.substr(0, pos + 1) + L"opciones.txt") : L"opciones.txt";
}

void LoadOptionsFromFile() {
    std::ifstream f(GetOptionsFilePath(), std::ios::binary);
    if (!f.is_open()) return;
    std::string line;
    if (std::getline(f, line)) {
        if (line.size() >= 1) optStartMinimized = (line.at(0) == '1');
        if (line.size() >= 2) optMinimizeToTray = (line.at(1) == '1');
    }
}

static void SaveOptionsToFile() {
    std::ofstream f(GetOptionsFilePath(), std::ios::binary);
    if (f.is_open()) {
        f << (optStartMinimized ? "1" : "0") << (optMinimizeToTray ? "1" : "0") << "\n";
    }
}

bool IsAutoStartEnabled() {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_PATH, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0, size = 0;
    LONG res = RegQueryValueExW(hKey, REG_APP_NAME, NULL, &type, NULL, &size);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS && size > 2);
}

void SetAutoStartEnabled(bool enable) {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_PATH, 0, KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return;
    }
    if (enable) {
        std::wstring cmd = L"\"" + GetExeFullPath() + L"\"";
        RegSetValueExW(hKey, REG_APP_NAME, 0, REG_SZ,
            (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(hKey, REG_APP_NAME);
    }
    RegCloseKey(hKey);
}

static LRESULT CALLBACK OptionsWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        HFONT hFont = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        hChkAutoStart = CreateWindowW(L"BUTTON", L"Iniciar autom\u00E1ticamente al encender Windows",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 20, 380, 26, hwnd, (HMENU)ID_OPT_AUTOSTART, NULL, NULL);
        SendMessageW(hChkAutoStart, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkAutoStart, BM_SETCHECK, IsAutoStartEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);

        hChkStartMin = CreateWindowW(L"BUTTON", L"Iniciar minimizado en la bandeja del sistema (Tray)",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 54, 380, 26, hwnd, (HMENU)ID_OPT_STARTMIN, NULL, NULL);
        SendMessageW(hChkStartMin, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkStartMin, BM_SETCHECK, optStartMinimized ? BST_CHECKED : BST_UNCHECKED, 0);

        hChkMinTray = CreateWindowW(L"BUTTON", L"Minimizar y cerrar (X) hacia la bandeja (Tray)",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 88, 380, 26, hwnd, (HMENU)ID_OPT_MINTRAY, NULL, NULL);
        SendMessageW(hChkMinTray, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkMinTray, BM_SETCHECK, optMinimizeToTray ? BST_CHECKED : BST_UNCHECKED, 0);

        HWND hBtnSave = CreateWindowW(L"BUTTON", L"Guardar Opciones",
            WS_VISIBLE | WS_CHILD,
            140, 132, 145, 32, hwnd, (HMENU)ID_OPT_SAVE, NULL, NULL);
        SendMessageW(hBtnSave, WM_SETFONT, (WPARAM)hFont, TRUE);
        break;
    }

    case WM_COMMAND: {
        if (LOWORD(wParam) == ID_OPT_SAVE) {
            bool autoRun = (SendMessageW(hChkAutoStart, BM_GETCHECK, 0, 0) == BST_CHECKED);
            optStartMinimized = (SendMessageW(hChkStartMin, BM_GETCHECK, 0, 0) == BST_CHECKED);
            optMinimizeToTray = (SendMessageW(hChkMinTray, BM_GETCHECK, 0, 0) == BST_CHECKED);

            SetAutoStartEnabled(autoRun);
            SaveOptionsToFile();

            MessageBoxW(hwnd, L"Opciones guardadas correctamente.", L"Opciones", MB_OK | MB_ICONINFORMATION);
            DestroyWindow(hwnd);
            hOptWnd = NULL;
        }
        break;
    }

    case WM_CLOSE:
        DestroyWindow(hwnd);
        hOptWnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void RegisterOptionsClass(HINSTANCE hInstance) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = OptionsWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"OptionsWindowClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);
}

void OpenOptionsWindow(HWND parent) {
    if (!hOptWnd) {
        hOptWnd = CreateWindowExW(0, L"OptionsWindowClass", L"Opciones del Reloj",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            CW_USEDEFAULT, CW_USEDEFAULT, 430, 215, NULL, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hOptWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hOptWnd);
    }
}