#include "updater.h"
#include <thread>
#include "options_window.h"
#include "audio_ui.h"
#include "config_json.h"
#include "tv_cast.h"
#include "dlna_cast.h"
#include "telegram_notify.h"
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
#define ID_TAB_GENERAL     900
#define ID_TAB_TV          901
#define ID_TAB_TG          902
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
#define ID_OPT_TVCASTTEST 820
#define ID_OPT_TVCASTSTOP 821
#define ID_OPT_UPDCHECK   822
#define ID_OPT_UPDREPO    823
#define ID_OPT_TVOFF      824
#define ID_OPT_DEBUG      830
#define ID_OPT_TVSTATUS   825
#define ID_OPT_TVVOLUP    826
#define ID_OPT_TVVOLDN    827
#define ID_OPT_TVCHUP     828
#define ID_OPT_TVCHDN     829
#define ID_OPT_TG_EN       840
#define ID_OPT_TG_TOKEN    841
#define ID_OPT_TG_CHATID   842
#define ID_OPT_TG_TEST     843
#define ID_OPT_TG_MAPS     844
#define WM_TV_STATE_DONE  (WM_APP + 10)

#define WM_TV_SCAN_DONE  (WM_USER + 77)
bool optStartMinimized = false;
bool optDebugLogs = true;
bool g_tvWasOffBeforeAlarm = false;
bool g_tvIsNonAndroid = false;
int optAlarmDurationMins = 5;
bool optTurnOffTvAfterAlarm = true;
bool optMuteSounds = true;
int optDebugLevel = 0;
int optHttpPort = 18923;
static HWND hChkDebug = NULL;
bool optMinimizeToTray = true;
static HWND hBtnTabGeneral = NULL, hBtnTabTv = NULL, hBtnTabTg = NULL;
static int  g_currentTab = 0;
static std::vector<HWND> g_generalCtrls, g_tvCtrls, g_tgCtrls;
static std::vector<HWND> g_alwaysVisible;
static HWND hOptionsWnd = NULL, hMainParent = NULL;
static HWND hChkStartup = NULL, hChkMin = NULL, hChkTray = NULL, hLblFont = NULL;
static HWND hChkTvEn = NULL, hChkTvMaps = NULL, hChkSrvMode = NULL;
static HWND hEditTvName = NULL, hEditTvPin = NULL, hComboTvMethod = NULL;
static HWND hEditTvMac = NULL, hListTvMacs = NULL, hEditUpdRepo = NULL;
static HWND hBtnCastTest = NULL, hBtnCastStop = NULL;
static HWND hLblTvState = NULL;
static HWND hBtnVolUp = NULL, hBtnVolDown = NULL;
static HWND hBtnChUp = NULL, hBtnChDown = NULL;
static HWND hChkTgEn = NULL, hChkTgMaps = NULL, hEditTgToken = NULL, hEditTgChat = NULL;
static bool g_tvTestActive = false;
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

static void PaintTabButton(LPDRAWITEMSTRUCT dis, bool active) {
  HDC hdc = dis->hDC;
  RECT r = dis->rcItem;
  
  // Rellenar con el color de fondo de la ventana para borrar el relieve del botÃ³n
  FillRect(hdc, &r, (HBRUSH)(COLOR_BTNFACE + 1));

  // Dibujar texto
  wchar_t txt[64] = L"";
  GetWindowTextW(dis->hwndItem, txt, 63);
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, active ? RGB(0, 102, 204) : RGB(90, 90, 90));
  HFONT hf = CreateFontW(15, 0, 0, 0, active ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  HGDIOBJ of = SelectObject(hdc, hf);
  DrawTextW(hdc, txt, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  SelectObject(hdc, of); DeleteObject(hf);

  // LÃ­nea inferior azul si estÃ¡ activo
  if (active) {
    HPEN pn = CreatePen(PS_SOLID, 3, RGB(0, 102, 204));
    HGDIOBJ op = SelectObject(hdc, pn);
    MoveToEx(hdc, r.left + 4, r.bottom - 2, NULL);
    LineTo(hdc, r.right - 4, r.bottom - 2);
    SelectObject(hdc, op); DeleteObject(pn);
  }
}

static void SwitchOptionsTab(int tab) {
  g_currentTab = tab;
  for (HWND h : g_generalCtrls) ShowWindow(h, tab == 0 ? SW_SHOW : SW_HIDE);
  for (HWND h : g_tvCtrls)      ShowWindow(h, tab == 1 ? SW_SHOW : SW_HIDE);
  for (HWND h : g_tgCtrls)      ShowWindow(h, tab == 2 ? SW_SHOW : SW_HIDE);
  if (hBtnTabGeneral) InvalidateRect(hBtnTabGeneral, NULL, TRUE);
  if (hBtnTabTv)      InvalidateRect(hBtnTabTv,      NULL, TRUE);
  if (hBtnTabTg)      InvalidateRect(hBtnTabTg,      NULL, TRUE);
}

LRESULT CALLBACK OptionsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
  case WM_CREATE: {
    HFONT hf = CreateFontW(15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    auto mk = [&](std::vector<HWND>& group, const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id) -> HWND {
      HWND c = CreateWindowW(cls, txt, WS_CHILD | WS_VISIBLE | st, x, y, w, h, hwnd, (HMENU)(INT_PTR)id, 0, 0);
      SendMessageW(c, WM_SETFONT, (WPARAM)hf, TRUE);
      group.push_back(c);
      return c;
    };

    // ==================== BARRA DE PESTAÃ‘AS ====================
    hBtnTabGeneral = CreateWindowW(L"STATIC", L"General", WS_CHILD | WS_VISIBLE | SS_NOTIFY | SS_CENTER | SS_CENTERIMAGE, 20, 12, 130, 34, hwnd, (HMENU)ID_TAB_GENERAL, 0, 0);
    SendMessageW(hBtnTabGeneral, WM_SETFONT, (WPARAM)hf, TRUE);
    hBtnTabTv = CreateWindowW(L"STATIC", L"Televisiones", WS_CHILD | WS_VISIBLE | SS_NOTIFY | SS_CENTER | SS_CENTERIMAGE, 155, 12, 130, 34, hwnd, (HMENU)ID_TAB_TV, 0, 0);
    SendMessageW(hBtnTabTv, WM_SETFONT, (WPARAM)hf, TRUE);
    hBtnTabTg = CreateWindowW(L"STATIC", L"Telegram", WS_CHILD | WS_VISIBLE | SS_NOTIFY | SS_CENTER | SS_CENTERIMAGE, 290, 12, 130, 34, hwnd, (HMENU)ID_TAB_TG, 0, 0);
    SendMessageW(hBtnTabTg, WM_SETFONT, (WPARAM)hf, TRUE);

    // ==================== PESTAÃ‘A GENERAL ====================
    hChkStartup = mk(g_generalCtrls, L"BUTTON", L"Iniciar autom\u00E1ticamente con Windows", BS_AUTOCHECKBOX, 20, 60, 400, 22, ID_OPT_STARTUP);
    SendMessageW(hChkStartup, BM_SETCHECK, IsAutoStartEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);
    hChkMin = mk(g_generalCtrls, L"BUTTON", L"Iniciar minimizado en la bandeja (Tray)", BS_AUTOCHECKBOX, 20, 88, 400, 22, ID_OPT_MINIMIZED);
    SendMessageW(hChkMin, BM_SETCHECK, optStartMinimized ? BST_CHECKED : BST_UNCHECKED, 0);
    hChkTray = mk(g_generalCtrls, L"BUTTON", L"Minimizar y cerrar (X) hacia la bandeja (Tray)", BS_AUTOCHECKBOX, 20, 116, 400, 22, ID_OPT_TRAY);
    SendMessageW(hChkTray, BM_SETCHECK, optMinimizeToTray ? BST_CHECKED : BST_UNCHECKED, 0);
    hChkDebug = mk(g_generalCtrls, L"BUTTON", L"Guardar Debug Logs", BS_AUTOCHECKBOX, 20, 150, 400, 22, ID_OPT_DEBUG);
    SendMessageW(hChkDebug, BM_SETCHECK, optDebugLogs ? BST_CHECKED : BST_UNCHECKED, 0);

    hLblFont = mk(g_generalCtrls, L"STATIC", (L"Fuente: " + currentFontName).c_str(), 0, 20, 180, 250, 22, 0);
    mk(g_generalCtrls, L"BUTTON", L"Fuente...", 0, 280, 178, 140, 26, ID_OPT_FONT);

    mk(g_generalCtrls, L"STATIC", L"", SS_ETCHEDHORZ, 20, 218, 400, 1, 0);
    mk(g_generalCtrls, L"BUTTON", L"Exportar JSON...", 0, 20, 232, 400, 28, ID_OPT_EXPORT);
    mk(g_generalCtrls, L"BUTTON", L"Importar JSON...", 0, 20, 266, 400, 28, ID_OPT_IMPORT);
    mk(g_generalCtrls, L"STATIC", L"", SS_ETCHEDHORZ, 20, 308, 400, 1, 0);
    mk(g_generalCtrls, L"STATIC", (L"Versi\u00F3n: v" + GetCurrentExeVersion()).c_str(), 0, 20, 318, 400, 22, 0);
    mk(g_generalCtrls, L"STATIC", (L"GitHub: " + optGithubRepo).c_str(), 0, 20, 342, 400, 22, 0);
    mk(g_generalCtrls, L"BUTTON", L"\u21BB Buscar actualizaciones", 0, 20, 372, 400, 28, ID_OPT_UPDCHECK);

    // ==================== PESTAÃ‘A TELEVISIONES ====================
    hChkTvEn = mk(g_tvCtrls, L"BUTTON", L"Encender TVs (Wake-on-LAN)", BS_AUTOCHECKBOX, 20, 60, 400, 22, ID_OPT_TVEN);
    SendMessageW(hChkTvEn, BM_SETCHECK, optTvEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    hChkTvMaps = mk(g_tvCtrls, L"BUTTON", L"Enviar mapas (Rutas/Farmacias)", BS_AUTOCHECKBOX, 20, 88, 400, 22, ID_OPT_TVMAPS);
    SendMessageW(hChkTvMaps, BM_SETCHECK, optTvCastMaps ? BST_CHECKED : BST_UNCHECKED, 0);
    hChkSrvMode = mk(g_tvCtrls, L"BUTTON", L"Modo Servidor (solo TV)", BS_AUTOCHECKBOX, 20, 116, 400, 22, ID_OPT_SRVMODE);
    SendMessageW(hChkSrvMode, BM_SETCHECK, optServerMode ? BST_CHECKED : BST_UNCHECKED, 0);

    mk(g_tvCtrls, L"STATIC", L"IP / TV:", 0, 20, 150, 40, 20, 0);
    hEditTvName = mk(g_tvCtrls, L"EDIT", optTvName.c_str(), WS_BORDER|ES_AUTOHSCROLL, 65, 148, 355, 24, ID_OPT_TVNAME);
    mk(g_tvCtrls, L"STATIC", L"M\u00E9todo:", 0, 20, 182, 50, 20, 0);
    hComboTvMethod = mk(g_tvCtrls, L"COMBOBOX", L"", CBS_DROPDOWNLIST|WS_VSCROLL, 75, 180, 345, 160, ID_OPT_TVMETHOD);
    SendMessageW(hComboTvMethod, CB_ADDSTRING, 0, (LPARAM)L"Auto (ADB + DLNA)");
    SendMessageW(hComboTvMethod, CB_ADDSTRING, 0, (LPARAM)L"ADB + AirScreen");
    SendMessageW(hComboTvMethod, CB_ADDSTRING, 0, (LPARAM)L"DLNA / UPnP puro");
    SendMessageW(hComboTvMethod, CB_ADDSTRING, 0, (LPARAM)L"Navegador Silk (ADB)");
    SendMessageW(hComboTvMethod, CB_ADDSTRING, 0, (LPARAM)L"AirPlay");
    SendMessageW(hComboTvMethod, CB_SETCURSEL, optTvMethod, 0);

    mk(g_tvCtrls, L"STATIC", L"MAC TV:", 0, 20, 214, 50, 20, 0);
    hEditTvMac = mk(g_tvCtrls, L"EDIT", L"", WS_BORDER|ES_AUTOHSCROLL, 75, 212, 100, 24, ID_OPT_TVMAC);
    mk(g_tvCtrls, L"STATIC", L"PIN:", 0, 185, 214, 30, 20, 0);
    hEditTvPin = mk(g_tvCtrls, L"EDIT", optTvPin.c_str(), WS_BORDER|ES_AUTOHSCROLL, 215, 212, 55, 24, ID_OPT_TVPIN);
    mk(g_tvCtrls, L"BUTTON", L"+ A\u00F1adir", 0, 280, 212, 140, 24, ID_OPT_TVADD);

    hListTvMacs = mk(g_tvCtrls, L"LISTBOX", L"", WS_BORDER|WS_VSCROLL|LBS_NOTIFY, 20, 244, 180, 100, ID_OPT_TVLIST);
    RefreshTvMacList();

    mk(g_tvCtrls, L"STATIC", L"Estado:", 0, 215, 250, 45, 20, 0);
    hLblTvState = mk(g_tvCtrls, L"STATIC", L"---", SS_LEFT|SS_NOTIFY, 260, 250, 120, 20, ID_OPT_TVSTATUS);
    mk(g_tvCtrls, L"BUTTON", L"\u21BB", 0, 380, 248, 40, 24, ID_OPT_TVSTATUS + 1000);

    mk(g_tvCtrls, L"STATIC", L"Vol:", 0, 215, 280, 35, 20, 0);
    hBtnVolDown = mk(g_tvCtrls, L"BUTTON", L"\u2212", 0, 250, 278, 80, 24, ID_OPT_TVVOLDN);
    hBtnVolUp   = mk(g_tvCtrls, L"BUTTON", L"+",     0, 340, 278, 80, 24, ID_OPT_TVVOLUP);

    mk(g_tvCtrls, L"STATIC", L"Canal:", 0, 215, 310, 45, 20, 0);
    hBtnChDown = mk(g_tvCtrls, L"BUTTON", L"\u2212", 0, 250, 308, 80, 24, ID_OPT_TVCHDN);
    hBtnChUp   = mk(g_tvCtrls, L"BUTTON", L"+",     0, 340, 308, 80, 24, ID_OPT_TVCHUP);

    mk(g_tvCtrls, L"BUTTON", L"Quitar MAC", 0, 20, 340, 180, 28, ID_OPT_TVDEL);
    mk(g_tvCtrls, L"BUTTON", L"Buscar SmartTVs", 0, 210, 340, 210, 28, ID_OPT_TVSCAN);

    hBtnCastTest = mk(g_tvCtrls, L"BUTTON", L"Probar Enviar a TV", BS_OWNERDRAW, 20, 376, 180, 28, ID_OPT_TVCASTTEST);
    hBtnCastStop = mk(g_tvCtrls, L"BUTTON", L"Detener Prueba TV", BS_OWNERDRAW, 210, 376, 210, 28, ID_OPT_TVCASTSTOP);

    mk(g_tvCtrls, L"BUTTON", L"Encender TV (WOL)", 0, 20, 412, 180, 28, ID_OPT_TVTEST);
    mk(g_tvCtrls, L"BUTTON", L"Apagar TV (ADB)", 0, 210, 412, 210, 28, ID_OPT_TVOFF);

    // ==================== PESTAÃ‘A TELEGRAM ====================
    hChkTgEn = mk(g_tgCtrls, L"BUTTON", L"Enviar avisos por Telegram", BS_AUTOCHECKBOX, 20, 60, 400, 22, ID_OPT_TG_EN);
    SendMessageW(hChkTgEn, BM_SETCHECK, optTelegramEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    mk(g_tgCtrls, L"STATIC", L"Bot Token (de @BotFather):", 0, 20, 96, 400, 20, 0);
    hEditTgToken = mk(g_tgCtrls, L"EDIT", optTelegramBotToken.c_str(), WS_BORDER|ES_AUTOHSCROLL, 20, 118, 400, 26, ID_OPT_TG_TOKEN);

    mk(g_tgCtrls, L"STATIC", L"Chat ID (ID o -100...):", 0, 20, 156, 400, 20, 0);
    hEditTgChat = mk(g_tgCtrls, L"EDIT", optTelegramChatId.c_str(), WS_BORDER|ES_AUTOHSCROLL, 20, 178, 400, 26, ID_OPT_TG_CHATID);

    hChkTgMaps = mk(g_tgCtrls, L"BUTTON", L"A\u00F1adir enlace al mapa", BS_AUTOCHECKBOX, 20, 218, 400, 22, ID_OPT_TG_MAPS);
    SendMessageW(hChkTgMaps, BM_SETCHECK, optTelegramSendMaps ? BST_CHECKED : BST_UNCHECKED, 0);

    mk(g_tgCtrls, L"BUTTON", L"Probar conexi\u00F3n Telegram", 0, 20, 252, 400, 30, ID_OPT_TG_TEST);

    mk(g_tgCtrls, L"STATIC", L"", SS_ETCHEDHORZ, 20, 300, 400, 1, 0);
    mk(g_tgCtrls, L"STATIC", L"C\u00F3mo obtenerlos:\n1. Telegram, busca @BotFather, /newbot.\n2. Env\u00EDa un mensaje al bot.\n3. Visita api.telegram.org/bot<TU_TOKEN>/getUpdates", 0, 20, 310, 400, 60, 0);

    // ==================== PIE: Guardar centrado ====================
    mk(g_alwaysVisible, L"BUTTON", L"Guardar Opciones", BS_DEFPUSHBUTTON, 120, 450, 200, 32, ID_OPT_SAVE);

    if (!optTvName.empty()) {
      std::wstring ip0 = optTvName;
      if (hLblTvState) SetWindowTextW(hLblTvState, L"Consultando...");
      std::thread([hwnd, ip0]() { bool on = TvIsOnByAdb(ip0); PostMessageW(hwnd, WM_TV_STATE_DONE, on ? 1 : 0, 0); }).detach();
    }
    SwitchOptionsTab(0);
    return 0;
  }
    case WM_CTLCOLORSTATIC: {
    HDC hdc = (HDC)wParam;
    HWND hCtrl = (HWND)lParam;
    if (hCtrl == hBtnTabGeneral || hCtrl == hBtnTabTv || hCtrl == hBtnTabTg) {
      bool active = (hCtrl == hBtnTabGeneral && g_currentTab == 0) ||
                    (hCtrl == hBtnTabTv && g_currentTab == 1) ||
                    (hCtrl == hBtnTabTg && g_currentTab == 2);
      SetTextColor(hdc, active ? RGB(0, 102, 204) : RGB(90, 90, 90));
      SetBkMode(hdc, TRANSPARENT);
      return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    break;
  }
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    int code = HIWORD(wParam);

    if (id == ID_TAB_GENERAL && code == STN_CLICKED) { SwitchOptionsTab(0); return 0; }
    if (id == ID_TAB_TV      && code == STN_CLICKED) { SwitchOptionsTab(1); return 0; }
    if (id == ID_TAB_TG      && code == STN_CLICKED) { SwitchOptionsTab(2); return 0; }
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
    } else if (id == ID_OPT_TVCASTTEST) {
      std::vector<wchar_t> bn(128, 0); GetWindowTextW(hEditTvName, bn.data(), 127); optTvName = bn.data();
      optTvMethod = (int)SendMessageW(hComboTvMethod, CB_GETCURSEL, 0, 0); if (optTvMethod < 0) optTvMethod = 0;
      bool prevEn = optTvEnabled; optTvEnabled = true;
      g_tvTestActive = true; if (hBtnCastTest) InvalidateRect(hBtnCastTest, NULL, FALSE); if (hBtnCastStop) InvalidateRect(hBtnCastStop, NULL, FALSE); TriggerTvAlarmCast(-1, L"PRUEBA DE ALARMA EN TV");
      optTvEnabled = prevEn;
    } else if (id == ID_OPT_UPDCHECK) { std::vector<wchar_t> ur(128, 0); GetWindowTextW(hEditUpdRepo, ur.data(), 127); optGithubRepo = ur.data(); CheckGitHubUpdatesAsync(hwnd, false); } else if (id == ID_OPT_TVCASTSTOP) {
      g_tvTestActive = false; if (hBtnCastTest) InvalidateRect(hBtnCastTest, NULL, FALSE); if (hBtnCastStop) InvalidateRect(hBtnCastStop, NULL, FALSE); StopTvAlarmCast();
    } else if (id == ID_OPT_TVTEST) {
      std::vector<wchar_t> b(128, 0); GetWindowTextW(hEditTvName, b.data(), 127); optTvName = b.data();
      SendWakeOnLanAll();
      ResetAdbWarnState();
      if (hMainParent) InvalidateRect(hMainParent, NULL, FALSE);
      if (hLblTvState) SetWindowTextW(hLblTvState, L"Encendiendo...");
      std::wstring wolIp = optTvName;
      std::thread([hwnd, wolIp]() {
        for (int i = 0; i < 15; ++i) {
          Sleep(2000);
          if (TvIsOnByAdb(wolIp)) { PostMessageW(hwnd, WM_TV_STATE_DONE, 1, 0); return; }
        }
        PostMessageW(hwnd, WM_TV_STATE_DONE, 0, 0);
      }).detach();
      MessageBoxW(hwnd, L"Paquetes Wake-on-LAN enviados. Comprobando estado...", L"Probar WOL", MB_OK | MB_ICONINFORMATION);
    } else if (id == ID_OPT_TVSCAN) {
      SetWindowTextW(hwnd, L"Opciones del Reloj (Buscando SmartTVs...)");
      std::thread([hwnd]() { auto list = DiscoverSmartTvs(2200); auto* hl = new std::vector<SmartTvDevice>(std::move(list)); if (IsWindow(hwnd)) PostMessageW(hwnd, WM_TV_SCAN_DONE, 0, (LPARAM)hl); else delete hl; }).detach();
    } else if (id == ID_OPT_TG_TEST) {
      std::vector<wchar_t> tk(256,0), ch(128,0);
      GetWindowTextW(hEditTgToken, tk.data(), 255);
      GetWindowTextW(hEditTgChat,  ch.data(), 127);
      if (tk[0] == 0 || ch[0] == 0) {
        MessageBoxW(hwnd, L"Rellena Bot Token y Chat ID primero.",
                    L"Telegram", MB_OK | MB_ICONWARNING);
        return 0;
      }
      std::wstring prevTok = optTelegramBotToken, prevCh = optTelegramChatId;
      bool prevEn = optTelegramEnabled;
      optTelegramBotToken = tk.data(); optTelegramChatId = ch.data();
      optTelegramEnabled  = true;
      bool ok = TelegramTestConnection();
      std::wstring tgErr = TelegramGetLastError();
      optTelegramBotToken = prevTok; optTelegramChatId = prevCh; optTelegramEnabled = prevEn;
      if (ok) {
          MessageBoxW(hwnd, L"\u2705 Mensaje de prueba enviado. Revisa tu Telegram.",
              L"Probar Telegram", MB_OK | MB_ICONINFORMATION);
      } else {
          std::wstring msg = L"\u274C No se pudo enviar el mensaje de prueba.\n\n";
          if (!tgErr.empty()) msg += tgErr;
          else msg += L"Revisa token, chat_id y conexi\u00F3n.";
          MessageBoxW(hwnd, msg.c_str(), L"Probar Telegram", MB_OK | MB_ICONERROR);
      }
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
    } else if ((id == ID_OPT_TVSTATUS && code == STN_CLICKED) ||
               (id != ID_OPT_TVSTATUS && (id == ID_OPT_TVVOLUP || id == ID_OPT_TVVOLDN ||
                id == ID_OPT_TVCHUP || id == ID_OPT_TVCHDN))) {
      std::vector<wchar_t> b(128, 0);
      GetWindowTextW(hEditTvName, b.data(), 127);
      std::wstring ip = b.data();
      if (ip.empty()) {
        MessageBoxW(hwnd, L"Primero indica la IP de la TV.", L"TV", MB_OK | MB_ICONWARNING);
        return 0;
      }
      optTvName = ip;
      if (id == ID_OPT_TVVOLUP)      std::thread([ip]() { TvVolumeUpByAdb(ip);    }).detach();
      else if (id == ID_OPT_TVVOLDN) std::thread([ip]() { TvVolumeDownByAdb(ip);  }).detach();
      else if (id == ID_OPT_TVCHUP)  std::thread([ip]() { TvChannelUpByAdb(ip);   }).detach();
      else if (id == ID_OPT_TVCHDN)  std::thread([ip]() { TvChannelDownByAdb(ip); }).detach();
      else if (id == ID_OPT_TVSTATUS) {
        if (hLblTvState) SetWindowTextW(hLblTvState, L"Consultando...");
        std::thread([hwnd, ip]() { bool on = TvIsOnByAdb(ip); PostMessageW(hwnd, WM_TV_STATE_DONE, on ? 1 : 0, 0); }).detach();
      }
    } else if (id == ID_OPT_TVOFF) {
      std::vector<wchar_t> b(128, 0);
      GetWindowTextW(hEditTvName, b.data(), 127);
      std::wstring ip = b.data();
      if (ip.empty()) {
        MessageBoxW(hwnd, L"Primero indica la IP de la TV.", L"Apagar TV", MB_OK | MB_ICONWARNING);
        return 0;
      }
      optTvName = ip;
      std::thread([ip]() { TvStandbyByAdb(ip); }).detach();
      MessageBoxW(hwnd, L"Comando de apagado (standby) enviado por ADB.", L"Apagar TV (ADB)", MB_OK | MB_ICONINFORMATION);
    } else if (id == ID_OPT_SAVE) {
      SetAutoStartEnabled(SendMessageW(hChkStartup, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optStartMinimized = (SendMessageW(hChkMin, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optMinimizeToTray = (SendMessageW(hChkTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optTvEnabled = (SendMessageW(hChkTvEn, BM_GETCHECK, 0, 0) == BST_CHECKED);
      optTvCastMaps = (SendMessageW(hChkTvMaps, BM_GETCHECK, 0, 0) == BST_CHECKED);
      bool prevServerMode = optServerMode;
      optServerMode = (SendMessageW(hChkSrvMode, BM_GETCHECK, 0, 0) == BST_CHECKED);
      if (prevServerMode && !optServerMode && hMainParent) {
          ShowWindow(hMainParent, SW_SHOW);
          SetForegroundWindow(hMainParent);
      }
      optDebugLogs = (SendMessageW(hChkDebug, BM_GETCHECK, 0, 0) == BST_CHECKED);
      if (!optDebugLogs) optDebugLevel = 0;
      else if (optDebugLevel == 0) optDebugLevel = 1;
      optMuteSounds = (optDebugLevel >= 2);
      std::vector<wchar_t> bn(128, 0), bp(32, 0); GetWindowTextW(hEditTvName, bn.data(), 127); GetWindowTextW(hEditTvPin, bp.data(), 31);
      optTvName = bn.data(); optTvPin = bp.data();
      optTvMethod = (int)SendMessageW(hComboTvMethod, CB_GETCURSEL, 0, 0); if (optTvMethod < 0) optTvMethod = 0;
      optTelegramEnabled  = (SendMessageW(hChkTgEn,   BM_GETCHECK, 0, 0) == BST_CHECKED);
      optTelegramSendMaps = (SendMessageW(hChkTgMaps, BM_GETCHECK, 0, 0) == BST_CHECKED);
      {
        std::vector<wchar_t> tt(256,0), cc(128,0);
        GetWindowTextW(hEditTgToken, tt.data(), 255);
        GetWindowTextW(hEditTgChat,  cc.data(), 127);
        optTelegramBotToken = tt.data();
        optTelegramChatId   = cc.data();
      }
      std::vector<wchar_t> ur(128, 0); GetWindowTextW(hEditUpdRepo, ur.data(), 127); optGithubRepo = ur.data(); SaveAllToJsonFile(); DestroyWindow(hwnd);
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
  case WM_TV_STATE_DONE: {
    if (hLblTvState) {
      bool on = (wParam == 1);
      SetWindowTextW(hLblTvState, on ? L"ENCENDIDA" : L"STANDBY / APAGADA");
      InvalidateRect(hLblTvState, NULL, TRUE);
    }
    if (wParam == 1) { ResetAdbWarnState(); if (hMainParent) InvalidateRect(hMainParent, NULL, FALSE); }
    return 0;
  }
  case WM_DRAWITEM: {
    LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
    if (dis->CtlID == ID_OPT_TVCASTTEST || dis->CtlID == ID_OPT_TVCASTSTOP) {
      COLORREF bg = RGB(58, 66, 78);
      if (dis->CtlID == ID_OPT_TVCASTTEST) bg = g_tvTestActive ? RGB(34, 165, 72) : RGB(58, 66, 78);
      else bg = g_tvTestActive ? RGB(210, 42, 42) : RGB(225, 225, 225);
      if (dis->itemState & ODS_SELECTED) bg = RGB(GetRValue(bg) * 3 / 4, GetGValue(bg) * 3 / 4, GetBValue(bg) * 3 / 4);
      HBRUSH br = CreateSolidBrush(bg); HPEN pn = CreatePen(PS_SOLID, 1, RGB(220, 220, 220));
      HGDIOBJ ob = SelectObject(dis->hDC, br); HGDIOBJ op = SelectObject(dis->hDC, pn);
      RoundRect(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom, 6, 6);
      SelectObject(dis->hDC, ob); SelectObject(dis->hDC, op); DeleteObject(br); DeleteObject(pn);
      wchar_t txt[64] = L""; GetWindowTextW(dis->hwndItem, txt, 63);
      SetBkMode(dis->hDC, TRANSPARENT); SetTextColor(dis->hDC, (g_tvTestActive || dis->CtlID == ID_OPT_TVCASTTEST) ? RGB(255, 255, 255) : RGB(0, 0, 0));
      HFONT hf = CreateFontW(15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
      HGDIOBJ of = SelectObject(dis->hDC, hf);
      DrawTextW(dis->hDC, txt, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      SelectObject(dis->hDC, of); DeleteObject(hf);
      return TRUE;
    }
    break;
  }
  case WM_CLOSE: DestroyWindow(hwnd); return 0;
  case WM_DESTROY: hOptionsWnd = NULL; hChkStartup = hChkMin = hChkTray = hLblFont = hChkTvEn = hChkTvMaps = hChkSrvMode = hEditTvName = hEditTvPin = hComboTvMethod = hEditTvMac = hListTvMacs = hEditUpdRepo = hBtnCastTest = hBtnCastStop = hLblTvState = hBtnVolUp = hBtnVolDown = hBtnChUp = hBtnChDown = hChkDebug = hChkTgEn = hChkTgMaps = hEditTgToken = hEditTgChat = NULL; g_tvTestActive = false; return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
void RegisterOptionsClass(HINSTANCE hInst) {
  WNDCLASSW wc = {}; wc.lpfnWndProc = OptionsWndProc; wc.hInstance = hInst; wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); wc.lpszClassName = L"OptionsClockClass"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  RegisterClassW(&wc);
}
void OpenOptionsWindow(HWND parent) {
  hMainParent = parent;
  if (hOptionsWnd && IsWindow(hOptionsWnd)) {
      SetWindowPos(hOptionsWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
      SetForegroundWindow(hOptionsWnd);
      return;
  }
  RegisterOptionsClass(GetModuleHandleW(NULL));
  hOptionsWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"OptionsClockClass", L"Opciones del Reloj", WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 460, 540, NULL, NULL, GetModuleHandleW(NULL), NULL);
  if (hOptionsWnd && IsWindow(hOptionsWnd)) {
      SetWindowPos(hOptionsWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
}
