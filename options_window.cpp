#include <thread>
#include "options_window.h"
#include "audio_ui.h"
#include "config_json.h"
#include "tv_cast.h"
#include <commdlg.h>
#include <cstdio>
#pragma comment(lib, "comdlg32.lib")
#define ID_OPT_STARTUP   801
#define ID_OPT_MINIMIZED 802
#define ID_OPT_TRAY      803
#define ID_OPT_FONT      804
#define ID_OPT_EXPORT    805
#define ID_OPT_IMPORT    806
#define ID_OPT_SAVE      807
#define ID_OPT_TVEN      808
#define ID_OPT_TVNAME    809
#define ID_OPT_TVMAC     810
#define ID_OPT_TVADD     811
#define ID_OPT_TVDEL     812
#define ID_OPT_TVLIST    813
#define ID_OPT_TVTEST    814
#define ID_OPT_TVPIN     815
#define ID_OPT_TVSCAN    816
#define ID_OPT_TVMAPS    817
#define ID_OPT_TVMETHOD  818
#define ID_OPT_SRVMODE   819
#define WM_TV_SCAN_DONE  (WM_USER + 77)
bool optStartMinimized = false;
bool optMinimizeToTray = true;
static HWND hOptionsWnd = NULL, hMainParent = NULL;
static HWND hChkStartup = NULL, hChkMin = NULL, hChkTray = NULL, hLblFont = NULL;
static HWND hChkTvEn = NULL, hChkTvMaps = NULL, hChkSrvMode = NULL;
static HWND hEditTvName = NULL, hEditTvPin = NULL, hComboTvMethod = NULL;
static HWND hEditTvMac = NULL, hListTvMacs = NULL;
static std::vector<SmartTvDevice> lastScannedTvs;
bool IsAutoStartEnabled() {
  HKEY hk = NULL;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &hk) != ERROR_SUCCESS) return false;
  DWORD sz = 0; bool ok = (RegQueryValueExW(hk, L"RelojAlarmaDigital", NULL, NULL, NULL, &sz) == ERROR_SUCCESS);
  RegCloseKey(hk); return ok;
}
void SetAutoStartEnabled(bool enable) {
  HKEY hk = NULL;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0, KEY_WRITE, NULL, &hk, NULL) != ERROR_SUCCESS) return;
  if (enable) {
    wchar_t p[MAX_PATH] = L""; GetModuleFileNameW(NULL, p, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(p) + L"\"";
    RegSetValueExW(hk, L"RelojAlarmaDigital", 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
  } else RegDeleteValueW(hk, L"RelojAlarmaDigital");
  RegCloseKey(hk);
}
void LoadOptionsFromFile() { LoadAllFromJsonFile(); }
static void RefreshTvMacList() {
  if (!hListTvMacs) return;
  SendMessageW(hListTvMacs, LB_RESETCONTENT, 0, 0);
  for (const auto& m : optTvMacs) SendMessageW(hListTvMacs, LB_ADDSTRING, 0, (LPARAM)m.c_str());
}
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    if (id == ID_OPT_FONT) {
      LOGFONTW lf = {}; wcscpy_s(lf.lfFaceName, currentFontName.c_str());
      CHOOSEFONTW cf = { sizeof(cf) }; cf.hwndOwner = hwnd; cf.lpLogFont = &lf; cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
      if (ChooseFontW(&cf)) { currentFontName = lf.lfFaceName; SetWindowTextW(hLblFont, (L"Fuente del reloj: " + currentFontName).c_str()); if (hMainParent) InvalidateRect(hMainParent, NULL, FALSE); }
    } else if (id == ID_OPT_TVADD) {
      std::vector<wchar_t> b(64, 0); GetWindowTextW(hEditTvMac, b.data(), 63); std::wstring m(b.data());
      if (!m.empty()) { optTvMacs.push_back(m); SetWindowTextW(hEditTvMac, L""); RefreshTvMacList(); }
    } else if (id == ID_OPT_TVDEL) {
      int sel = (int)SendMessageW(hListTvMacs, LB_GETCURSEL, 0, 0);
      if (sel >= 0 && sel < (int)optTvMacs.size()) { optTvMacs.erase(optTvMacs.begin() + sel); RefreshTvMacList(); }
    } else if (id == ID_OPT_TVTEST) {
      std::vector<wchar_t> b(128, 0); GetWindowTextW(hEditTvName, b.data(), 127); optTvName = b.data();
      SendWakeOnLanAll();
      MessageBoxW(hwnd, L"Paquetes Wake-on-LAN enviados.", L"Probar WOL", MB_OK | MB_ICONINFORMATION);
    } else if (id == ID_OPT_TVSCAN) {
      SetWindowTextW(hwnd, L"Opciones del Reloj (Buscando SmartTVs...)");
      std::thread([hwnd]() { auto list = DiscoverSmartTvs(2200); auto* hl = new std::vector<SmartTvDevice>(std::move(list)); if (IsWindow(hwnd)) PostMessageW(hwnd, WM_TV_SCAN_DONE, 0, (LPARAM)hl); else delete hl; }).detach();
    } else if (id == ID_OPT_EXPORT) {
      std::vector<wchar_t> fn(MAX_PATH, 0); wcscpy_s(fn.data(), MAX_PATH, L"configuracion_backup.json");
      OPENFILENAMEW ofn = { sizeof(ofn) }; ofn.hwndOwner = hwnd; ofn.lpstrFilter = L"JSON (*.json)\0*.json\0"; ofn.lpstrFile = fn.data(); ofn.nMaxFile = MAX_PATH; ofn.Flags = OFN_OVERWRITEPROMPT; ofn.lpstrDefExt = L"json";
      if (GetSaveFileNameW(&ofn)) { SaveAllToJsonFile(fn.data()); MessageBoxW(hwnd, L"Configuraci\u00F3n exportada.", L"Exportar", MB_OK | MB_ICONINFORMATION); }
    } else if (id == ID_OPT_IMPORT) {
      std::vector<wchar_t> fn(MAX_PATH, 0); OPENFILENAMEW ofn = { sizeof(ofn) }; ofn.hwndOwner = hwnd; ofn.lpstrFilter = L"JSON (*.json)\0*.json\0"; ofn.lpstrFile = fn.data(); ofn.nMaxFile = MAX_PATH; ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameW(&ofn) && LoadAllFromJsonFile(fn.data())) {
        SendMessageW(hChkStartup, BM_SETCHECK, IsAutoStartEnabled()?BST_CHECKED:BST_UNCHECKED, 0);
        SendMessageW(hChkMin, BM_SETCHECK, optStartMinimized?BST_CHECKED:BST_UNCHECKED, 0);
        SendMessageW(hChkTray, BM_SETCHECK, optMinimizeToTray?BST_CHECKED:BST_UNCHECKED, 0);
        SendMessageW(hChkTvEn, BM_SETCHECK, optTvEnabled?BST_CHECKED:BST_UNCHECKED, 0);
        SendMessageW(hChkTvMaps, BM_SETCHECK, optTvCastMaps?BST_CHECKED:BST_UNCHECKED, 0);
        SendMessageW(hChkSrvMode, BM_SETCHECK, optServerMode?BST_CHECKED:BST_UNCHECKED, 0);
        SetWindowTextW(hEditTvName, optTvName.c_str()); SetWindowTextW(hEditTvPin, optTvPin.c_str());
        SendMessageW(hComboTvMethod, CB_SETCURSEL, optTvMethod, 0); RefreshTvMacList();
        if (hMainParent) InvalidateRect(hMainParent, NULL, FALSE);
      }
    } else if (id == ID_OPT_SAVE) {
      SetAutoStartEnabled(SendMessageW(hChkStartup, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optStartMinimized = (SendMessageW(hChkMin, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optMinimizeToTray = (SendMessageW(hChkTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optTvEnabled = (SendMessageW(hChkTvEn, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optTvCastMaps = (SendMessageW(hChkTvMaps, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optServerMode = (SendMessageW(hChkSrvMode, BM_GETCHECK, 0, 0) == BST_CHECKED);
      std::vector<wchar_t> bn(128, 0), bp(32, 0); GetWindowTextW(hEditTvName, bn.data(), 127); GetWindowTextW(hEditTvPin, bp.data(), 31);
      optTvName = bn.data(); optTvPin = bp.data();
      optTvMethod = (int)SendMessageW(hComboTvMethod, CB_GETCURSEL, 0, 0); if (optTvMethod < 0) optTvMethod = 0;
      SaveAllToJsonFile(); DestroyWindow(hwnd);
    }
    return 0;
  }
  case WM_TV_SCAN_DONE: {
    SetWindowTextW(hwnd, L"Opciones del Reloj"); auto* pl = (std::vector<SmartTvDevice>*)lParam;
    if (pl) { lastScannedTvs = std::move(*pl); delete pl; }
    if (lastScannedTvs.empty()) { MessageBoxW(hwnd, L"No se detectaron SmartTVs en red.", L"Buscar SmartTVs", MB_OK|MB_ICONINFORMATION); return 0; }
    HMENU hp = CreatePopupMenu();
    for (size_t i = 0; i < lastScannedTvs.size(); ++i) {
      const auto& d = lastScannedTvs.at(i);
      std::wstring lbl = d.name + L" [" + d.tvType + L"] - IP: " + d.ip + (d.mac.empty() ? L"" : (L" (MAC: " + d.mac + L")"));
      AppendMenuW(hp, MF_STRING, 9000 + (UINT)i, lbl.c_str());
    }
    POINT pt; GetCursorPos(&pt); int sel = TrackPopupMenu(hp, TPM_RETURNCMD|TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, 0); DestroyMenu(hp);
    if (sel >= 9000 && sel < 9000 + (int)lastScannedTvs.size()) {
      const auto& ch = lastScannedTvs.at(sel - 9000); SetWindowTextW(hEditTvName, ch.ip.c_str()); optTvName = ch.ip;
      if (!ch.mac.empty()) { bool ex = false; for (const auto& m : optTvMacs) if (_wcsicmp(m.c_str(), ch.mac.c_str()) == 0) ex = true; if (!ex) { optTvMacs.push_back(ch.mac); RefreshTvMacList(); } }
    }
    return 0;
  }
  case WM_CLOSE: DestroyWindow(hwnd); return 0;
  case WM_DESTROY: hOptionsWnd = NULL; hChkStartup = hChkMin = hChkTray = hLblFont = hChkTvEn = hChkTvMaps = hChkSrvMode = hEditTvName = hEditTvPin = hComboTvMethod = hEditTvMac = hListTvMacs = NULL; return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
void RegisterOptionsClass(HINSTANCE hInst) {
  WNDCLASSW wc = {}; wc.lpfnWndProc = OptionsWndProc; wc.hInstance = hInst; wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); wc.lpszClassName = L"OptionsClockClass"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  RegisterClassW(&wc);
}
void OpenOptionsWindow(HWND parent) {
  hMainParent = parent; if (hOptionsWnd && IsWindow(hOptionsWnd)) { SetForegroundWindow(hOptionsWnd); return; }
  RegisterOptionsClass(GetModuleHandleW(NULL));
  hOptionsWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"OptionsClockClass", L"Opciones del Reloj", WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 510, 505, parent, NULL, GetModuleHandleW(NULL), NULL);
}
