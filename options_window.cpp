#include <thread>
#include "options_window.h"
#include "config_json.h"
#include "tv_cast.h"
#include "audio_ui.h"
#include "alarm_manager.h"
#include <commdlg.h>
#include <fstream>
#include <string>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comdlg32.lib")

bool optStartMinimized = false;
bool optMinimizeToTray = true;

static HWND hOptWnd = NULL;
static HWND hChkAutoStart = NULL;
static HWND hChkStartMin = NULL;
static HWND hChkMinTray = NULL;
static HWND hLblFontName = NULL;
static HWND hChkTvEn = NULL;
static HWND hChkTvMaps = NULL;
static HWND hChkSrvMode = NULL;
static HWND hEditTvName = NULL;
static HWND hEditTvPin = NULL;
static HWND hComboTvMethod = NULL;
static HWND hEditTvMac = NULL;
static HWND hListTvMacs = NULL;
static std::vector<SmartTvDevice> lastScannedTvs;

#define ID_OPT_AUTOSTART 801
#define ID_OPT_STARTMIN  802
#define ID_OPT_MINTRAY   803
#define ID_OPT_SAVE      804
#define ID_OPT_FONT      805
#define ID_OPT_EXPJSON   806
#define ID_OPT_IMPJSON   807
#define ID_OPT_TVEN      808
#define ID_OPT_TVMAC     809
#define ID_OPT_TVTEST    811
#define ID_OPT_TVADD     812
#define ID_OPT_TVDEL     813
#define ID_OPT_TVNAME    814
#define ID_OPT_TVPIN     815
#define ID_OPT_TVSCAN    816
#define ID_OPT_TVMAPS    817
#define ID_OPT_TVMETHOD  818
#define ID_OPT_SRVMODE   819
#define WM_TV_SCAN_DONE  (WM_USER + 77)
static const wchar_t* REG_RUN_PATH = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* REG_APP_NAME = L"RelojAlarmaDigital";

static std::wstring GetExeFullPath() {
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, path, MAX_PATH);
    return std::wstring(path);
}

void LoadOptionsFromFile() {
    LoadAllFromJsonFile();
}

static void SaveOptionsToFile() {
    SaveAllToJsonFile();
}

bool IsAutoStartEnabled() {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_PATH, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = 0;
    LONG res = RegQueryValueExW(hKey, REG_APP_NAME, NULL, &type, NULL, &size);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS && size > 2);
}

void SetAutoStartEnabled(bool enable) {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_PATH, 0, KEY_WRITE, &hKey) != ERROR_SUCCESS) return;
    if (enable) {
        std::wstring cmd = L"\"" + GetExeFullPath() + L"\"";
        RegSetValueExW(hKey, REG_APP_NAME, 0, REG_SZ,
            (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(hKey, REG_APP_NAME);
    }
    RegCloseKey(hKey);
}

static void RefreshTvMacList() {
    if (!hListTvMacs) return;
    SendMessageW(hListTvMacs, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < optTvMacs.size(); ++i) {
        SendMessageW(hListTvMacs, LB_ADDSTRING, 0, (LPARAM)optTvMacs.at(i).c_str());
    }
}

static LRESULT CALLBACK OptionsWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        HFONT hFont = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        hChkAutoStart = CreateWindowW(L"BUTTON", L"Iniciar autom\u00E1ticamente al encender Windows",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 18, 400, 26, hwnd, (HMENU)ID_OPT_AUTOSTART, NULL, NULL);
        SendMessageW(hChkAutoStart, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkAutoStart, BM_SETCHECK, IsAutoStartEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);

        hChkStartMin = CreateWindowW(L"BUTTON", L"Iniciar minimizado en la bandeja del sistema (Tray)",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 50, 400, 26, hwnd, (HMENU)ID_OPT_STARTMIN, NULL, NULL);
        SendMessageW(hChkStartMin, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkStartMin, BM_SETCHECK, optStartMinimized ? BST_CHECKED : BST_UNCHECKED, 0);

        hChkMinTray = CreateWindowW(L"BUTTON", L"Minimizar y cerrar (X) hacia la bandeja (Tray)",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 82, 400, 26, hwnd, (HMENU)ID_OPT_MINTRAY, NULL, NULL);
        SendMessageW(hChkMinTray, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkMinTray, BM_SETCHECK, optMinimizeToTray ? BST_CHECKED : BST_UNCHECKED, 0);

        std::wstring fontTxt = L"Fuente del reloj: " + currentFontName;
        hLblFontName = CreateWindowW(L"STATIC", fontTxt.c_str(),
            WS_VISIBLE | WS_CHILD, 20, 120, 265, 24, hwnd, NULL, NULL, NULL);
        SendMessageW(hLblFontName, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnFont = CreateWindowW(L"BUTTON", L"Cambiar Fuente...",
            WS_VISIBLE | WS_CHILD, 290, 116, 132, 28, hwnd, (HMENU)ID_OPT_FONT, NULL, NULL);
        SendMessageW(hBtnFont, WM_SETFONT, (WPARAM)hFont, TRUE);

        hChkTvEn = CreateWindowW(L"BUTTON", L"Encender TVs (Wake-on-LAN) y enviar alarma",
            WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            20, 152, 400, 22, hwnd, (HMENU)ID_OPT_TVEN, NULL, NULL);
        SendMessageW(hChkTvEn, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hChkTvEn, BM_SETCHECK, optTvEnabled ? BST_CHECKED : BST_UNCHECKED, 0); hChkTvMaps = CreateWindowW(L"BUTTON", L"Enviar mapas (Rutas y Farmacias) a la TV", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 20, 174, 215, 20, hwnd, (HMENU)ID_OPT_TVMAPS, NULL, NULL); SendMessageW(hChkTvMaps, WM_SETFONT, (WPARAM)hFont, TRUE); SendMessageW(hChkTvMaps, BM_SETCHECK, optTvCastMaps ? BST_CHECKED : BST_UNCHECKED, 0); hChkSrvMode = CreateWindowW(L"BUTTON", L"Modo Servidor (solo TV/móvil)", WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX, 238, 174, 195, 20, hwnd, (HMENU)ID_OPT_SRVMODE, NULL, NULL); SendMessageW(hChkSrvMode, WM_SETFONT, (WPARAM)hFont, TRUE); SendMessageW(hChkSrvMode, BM_SETCHECK, optServerMode ? BST_CHECKED : BST_UNCHECKED, 0);

        HWND lTvN = CreateWindowW(L"STATIC", L"Nombre TV:", WS_VISIBLE | WS_CHILD, 20, 198, 92, 22, hwnd, NULL, NULL, NULL);
        SendMessageW(lTvN, WM_SETFONT, (WPARAM)hFont, TRUE);

        hEditTvName = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", optTvName.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL, 116, 195, 118, 24, hwnd, (HMENU)ID_OPT_TVNAME, NULL, NULL);
        SendMessageW(hEditTvName, WM_SETFONT, (WPARAM)hFont, TRUE); HWND lP=CreateWindowW(L"STATIC",L"PIN:",WS_VISIBLE|WS_CHILD,302,190,36,22,hwnd,NULL,NULL,NULL); SendMessageW(lP,WM_SETFONT,(WPARAM)hFont,TRUE); hEditTvPin=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",optTvPin.c_str(),WS_VISIBLE|WS_CHILD|ES_AUTOHSCROLL|ES_NUMBER,342,187,80,26,hwnd,(HMENU)ID_OPT_TVPIN,NULL,NULL); SendMessageW(hEditTvPin,WM_SETFONT,(WPARAM)hFont,TRUE);HWND lMac = CreateWindowW(L"STATIC", L"MAC TV:", WS_VISIBLE | WS_CHILD, 20, 224, 68, 22, hwnd, NULL, NULL, NULL);
        SendMessageW(lMac, WM_SETFONT, (WPARAM)hFont, TRUE);

        hEditTvMac = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL, 92, 221, 225, 26, hwnd, (HMENU)ID_OPT_TVMAC, NULL, NULL);
        SendMessageW(hEditTvMac, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnTvAdd = CreateWindowW(L"BUTTON", L"+ A\u00F1adir TV",
            WS_VISIBLE | WS_CHILD, 324, 221, 98, 26, hwnd, (HMENU)ID_OPT_TVADD, NULL, NULL);
        SendMessageW(hBtnTvAdd, WM_SETFONT, (WPARAM)hFont, TRUE);

        hListTvMacs = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_VISIBLE | WS_CHILD | LBS_NOTIFY | WS_VSCROLL,
            20, 254, 402, 72, hwnd, NULL, NULL, NULL);
        SendMessageW(hListTvMacs, WM_SETFONT, (WPARAM)hFont, TRUE);
        RefreshTvMacList();

        HWND hBtnTvDel = CreateWindowW(L"BUTTON", L"Quitar TV",
            WS_VISIBLE | WS_CHILD, 20, 332, 130, 28, hwnd, (HMENU)ID_OPT_TVDEL, NULL, NULL);
        SendMessageW(hBtnTvDel, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnTvTest = CreateWindowW(L"BUTTON", L"Probar Encender Todas (WOL)",
            WS_VISIBLE | WS_CHILD, 158, 332, 132, 28, hwnd, (HMENU)ID_OPT_TVTEST, NULL, NULL);
        SendMessageW(hBtnTvTest, WM_SETFONT, (WPARAM)hFont, TRUE); HWND hBtnTvScan = CreateWindowW(L"BUTTON", L"Buscar SmartTVs", WS_VISIBLE | WS_CHILD, 296, 332, 126, 28, hwnd, (HMENU)ID_OPT_TVSCAN, NULL, NULL); SendMessageW(hBtnTvScan, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnExp = CreateWindowW(L"BUTTON", L"Exportar JSON...",
            WS_VISIBLE | WS_CHILD, 20, 374, 194, 28, hwnd, (HMENU)ID_OPT_EXPJSON, NULL, NULL);
        SendMessageW(hBtnExp, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnImp = CreateWindowW(L"BUTTON", L"Importar JSON...",
            WS_VISIBLE | WS_CHILD, 228, 374, 194, 28, hwnd, (HMENU)ID_OPT_IMPJSON, NULL, NULL);
        SendMessageW(hBtnImp, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnSave = CreateWindowW(L"BUTTON", L"Guardar Opciones",
            WS_VISIBLE | WS_CHILD,
            145, 418, 160, 34, hwnd, (HMENU)ID_OPT_SAVE, NULL, NULL);
        SendMessageW(hBtnSave, WM_SETFONT, (WPARAM)hFont, TRUE);
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_OPT_FONT) {
            CHOOSEFONTW cf = { sizeof(CHOOSEFONTW) };
            LOGFONTW lf = {};
            wcscpy_s(lf.lfFaceName, currentFontName.c_str());
            cf.hwndOwner = hwnd;
            cf.lpLogFont = &lf;
            cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
            if (ChooseFontW(&cf)) {
                currentFontName = lf.lfFaceName;
                std::wstring fontTxt = L"Fuente del reloj: " + currentFontName;
                SetWindowTextW(hLblFontName, fontTxt.c_str());
                if (hMainWnd) InvalidateRect(hMainWnd, NULL, FALSE);
            }
        } else if (id == ID_OPT_TVADD) {
            wchar_t bMac[64] = {};
            GetWindowTextW(hEditTvMac, bMac, 64);
            std::wstring macStr = bMac;
            if (!macStr.empty()) {
                optTvMacs.push_back(macStr);
                SetWindowTextW(hEditTvMac, L"");
                RefreshTvMacList();
            }
        } else if (id == ID_OPT_TVDEL) {
            int sel = (int)SendMessageW(hListTvMacs, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)optTvMacs.size()) {
                optTvMacs.erase(optTvMacs.begin() + sel);
                RefreshTvMacList();
            }
        } else if (id == ID_OPT_TVSCAN) { SetWindowTextW(hwnd, L"Opciones del Reloj (Buscando SmartTVs en red...)"); std::thread([hwnd]() { auto list = DiscoverSmartTvs(2200); auto* heapList = new std::vector<SmartTvDevice>(std::move(list)); if (IsWindow(hwnd)) PostMessageW(hwnd, WM_TV_SCAN_DONE, 0, (LPARAM)heapList); else delete heapList; }).detach(); } else if (id == ID_OPT_TVTEST) {
            wchar_t curMac[64] = {}; GetWindowTextW(hEditTvMac, curMac, 64); if (curMac[0] != L'\0') SendWakeOnLan(curMac);
            SendWakeOnLanAll();
            MessageBoxW(hwnd, L"Paquetes Wake-on-LAN enviados a todas las TVs configuradas.", L"TV WOL", MB_OK | MB_ICONINFORMATION);
        } else if (id == ID_OPT_EXPJSON) {
            OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
            wchar_t path[MAX_PATH] = L"configuracion_backup.json";
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"JSON (*.json)\0*.json\0Todos\0*.*\0";
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_OVERWRITEPROMPT;
            if (GetSaveFileNameW(&ofn)) {
                SaveAllToJsonFile(path);
                MessageBoxW(hwnd, L"Configuraci\u00F3n exportada a JSON correctamente.", L"Exportar", MB_OK | MB_ICONINFORMATION);
            }
        } else if (id == ID_OPT_IMPJSON) {
            OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
            wchar_t path[MAX_PATH] = L"";
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"JSON (*.json)\0*.json\0Todos\0*.*\0";
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                if (LoadAllFromJsonFile(path)) {
                    SaveAllToJsonFile();
                    RefreshTvMacList();
                    if (hMainWnd) InvalidateRect(hMainWnd, NULL, FALSE);
                    if (hMgrWnd) SendMessageW(hMgrWnd, WM_USER + 1, 0, 0);
                    MessageBoxW(hwnd, L"Configuraci\u00F3n importada y aplicada.", L"Importar", MB_OK | MB_ICONINFORMATION);
                }
            }
        } else if (id == ID_OPT_SAVE) {
            bool autoRun = (SendMessageW(hChkAutoStart, BM_GETCHECK, 0, 0) == BST_CHECKED);
            optStartMinimized = (SendMessageW(hChkStartMin, BM_GETCHECK, 0, 0) == BST_CHECKED);
            optMinimizeToTray = (SendMessageW(hChkMinTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
            optTvEnabled = (SendMessageW(hChkTvEn, BM_GETCHECK, 0, 0) == BST_CHECKED); optTvCastMaps = (SendMessageW(hChkTvMaps, BM_GETCHECK, 0, 0) == BST_CHECKED); optServerMode = (SendMessageW(hChkSrvMode, BM_GETCHECK, 0, 0) == BST_CHECKED);
            wchar_t bTvN[128] = {}; GetWindowTextW(hEditTvName, bTvN, 128); optTvName = bTvN; wchar_t bTvP[32]={}; GetWindowTextW(hEditTvPin,bTvP,32); optTvPin=bTvP;SetAutoStartEnabled(autoRun);
            SaveOptionsToFile();
            if (hMainWnd) InvalidateRect(hMainWnd, NULL, FALSE);

            MessageBoxW(hwnd, L"Opciones guardadas correctamente.", L"Opciones", MB_OK | MB_ICONINFORMATION);
            DestroyWindow(hwnd);
            hOptWnd = NULL;
        }
        break;
    }

    case WM_TV_SCAN_DONE: { SetWindowTextW(hwnd, L"Opciones del Reloj"); auto* pList = (std::vector<SmartTvDevice>*)lParam; if (pList) { lastScannedTvs = std::move(*pList); delete pList; } if (lastScannedTvs.empty()) { MessageBoxW(hwnd, L"No se detectaron SmartTVs encendidas en la red local.", L"Buscar SmartTVs", MB_OK | MB_ICONINFORMATION); return 0; } HMENU hPop = CreatePopupMenu(); for (size_t i = 0; i < lastScannedTvs.size(); ++i) { const auto& d = lastScannedTvs[i]; std::wstring lbl = d.name + L" [" + d.tvType + L"] - IP: " + d.ip + (d.mac.empty() ? L"" : (L" (MAC: " + d.mac + L")" )); AppendMenuW(hPop, MF_STRING, 9000 + (UINT)i, lbl.c_str()); } POINT pt; GetCursorPos(&pt); int sel = TrackPopupMenu(hPop, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, NULL); DestroyMenu(hPop); if (sel >= 9000 && sel < 9000 + (int)lastScannedTvs.size()) { const auto& ch = lastScannedTvs[sel - 9000]; SetWindowTextW(hEditTvName, ch.ip.c_str()); optTvName = ch.ip; if (ch.tvType.find(L"DLNA") != std::wstring::npos) { optTvMethod = 0; SendMessageW(hComboTvMethod, CB_SETCURSEL, 0, 0); } else if (ch.tvType.find(L"AirPlay") != std::wstring::npos) { optTvMethod = 4; SendMessageW(hComboTvMethod, CB_SETCURSEL, 4, 0); } if (!ch.mac.empty()) { bool ex = false; for (const auto& m : optTvMacs) if (_wcsicmp(m.c_str(), ch.mac.c_str()) == 0) ex = true; if (!ex) { optTvMacs.push_back(ch.mac); RefreshTvMacList(); } } } return 0; }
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
    (void)parent;
    if (!hOptWnd) {
        hOptWnd = CreateWindowExW(0, L"OptionsWindowClass", L"Opciones del Reloj",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            CW_USEDEFAULT, CW_USEDEFAULT, 460, 515, NULL, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hOptWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hOptWnd);
    }
}








