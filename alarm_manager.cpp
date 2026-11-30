#include "alarm_manager.h"
#include <shellapi.h>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <algorithm>

#pragma comment(lib, "shell32.lib")

std::vector<AlarmItem> alarms;
std::wstring homeAddress = L"";
HWND hMgrWnd = NULL;

static HWND hListAlarms = NULL;
static HWND hMgrEditHome = NULL;
static HWND hMgrEditH = NULL;
static HWND hMgrEditM = NULL;
static HWND hMgrComboType = NULL;
static HWND hMgrEditMsg = NULL;

#define ID_MGR_LIST     201
#define ID_MGR_H        202
#define ID_MGR_M        203
#define ID_MGR_MSG      204
#define ID_MGR_ADD      205
#define ID_MGR_TOGGLE   206
#define ID_MGR_DEL      207
#define ID_MGR_TYPE     208
#define ID_MGR_HOME     209
#define ID_MGR_SAVEHOME 210
#define ID_MGR_ROUTE    211

static std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::vector<char> buf(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, buf.data(), size, NULL, NULL);
    return std::string(buf.data());
}

static std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    std::vector<wchar_t> buf(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, buf.data(), size);
    return std::wstring(buf.data());
}

static std::wstring UrlEncodeUtf8(const std::wstring& wstr) {
    std::string utf8 = WideToUtf8(wstr);
    std::wstring encoded;
    wchar_t hexBuf[ 8 ];
    for (unsigned char c : utf8) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += (wchar_t)c;
        } else if (c == ' ') {
            encoded += L'+';
        } else {
            swprintf(hexBuf, 8, L"%%%02X", c);
            encoded += hexBuf;
        }
    }
    return encoded;
}

void OpenGoogleMapsTransitRoute(const std::wstring& destination) {
    std::wstring url = L"https://google.com";
    if (!homeAddress.empty()) {
        url += L"&origin=" + UrlEncodeUtf8(homeAddress);
    }
    if (!destination.empty()) {
        url += L"&destination=" + UrlEncodeUtf8(destination);
    }
    ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

static std::wstring GetExeDirFile(const std::wstring& filename) {
    wchar_t exePath[ MAX_PATH ] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring path(exePath);
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return path.substr(0, pos + 1) + filename;
    }
    return filename;
}

static std::wstring EscapeNewlines(std::wstring s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\r') continue;
        if (c == L'\n') out += L"\\n";
        else if (c == L'|') out += L'-';
        else out += c;
    }
    return out;
}

static std::wstring UnescapeNewlines(const std::wstring& s) {
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[ i ] == L'\\' && i + 1 < s.size() && s[ i + 1 ] == L'n') {
            out += L'\n';
            i++;
        } else {
            out += s[ i ];
        }
    }
    return out;
}

void SaveHomeAddressToFile() {
    std::ofstream file(GetExeDirFile(L"config.txt"), std::ios::binary);
    if (!file.is_open()) return;
    file << WideToUtf8(homeAddress) << "\n";
}

static std::vector<std::wstring> savedDestinations;

static void LoadDestinations() {
    savedDestinations.clear();
    std::ifstream file(GetExeDirFile(L"destinos.txt"), std::ios::binary);
    if (!file.is_open()) return;

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::wstring d = TrimWString(Utf8ToWide(line));
        if (!d.empty()) {
            savedDestinations.push_back(d);
        }
    }
}

static void AddAndSaveDestination(const std::wstring& dest) {
    std::wstring clean = TrimWString(dest);
    if (clean.empty()) return;

    for (const auto& d : savedDestinations) {
        if (_wcsicmp(d.c_str(), clean.c_str()) == 0) return;
    }

    savedDestinations.push_back(clean);
    std::ofstream file(GetExeDirFile(L"destinos.txt"), std::ios::binary);
    if (!file.is_open()) return;

    for (const auto& d : savedDestinations) {
        file << WideToUtf8(d) << "\n";
    }
}

void SaveAlarmsToFile() {
    std::ofstream file(GetExeDirFile(L"alarmas.txt"), std::ios::binary);
    if (!file.is_open()) return;

    for (const auto& a : alarms) {
        file << (a.enabled ? 1 : 0) << "|"
             << a.type << "|"
             << a.hour << "|"
             << a.minute << "|"
             << WideToUtf8(EscapeNewlines(a.message)) << "\n";
    }
}

void LoadConfigAndAlarms() {
    LoadDestinations();
    std::ifstream cfg(GetExeDirFile(L"config.txt"), std::ios::binary);
    if (cfg.is_open()) {
        std::string line;
        if (std::getline(cfg, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            homeAddress = Utf8ToWide(line);
        }
    }

    alarms.clear();
    std::ifstream file(GetExeDirFile(L"alarmas.txt"), std::ios::binary);
    if (!file.is_open()) {
        alarms.push_back({ 9, 0, L"Es hora de aspirina", L"", true, 0 });
        SaveAlarmsToFile();
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        std::vector<size_t> sep;
        for (size_t i = 0; i < line.size(); ++i) {
            if (line.at(i) == '|') sep.push_back(i);
        }

        if (sep.size() >= 5) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int tp = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int h = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            int m = std::stoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1));
            std::wstring dest = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1, sep.at(4) - sep.at(3) - 1)));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(4) + 1)));
            alarms.push_back({ h, m, msg, dest, en, tp });
        } else if (sep.size() == 4) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int tp = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int h = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            int m = std::stoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1)));
            alarms.push_back({ h, m, msg, (tp > 0 ? msg : L""), en, tp });
        } else if (sep.size() == 3) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int h = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int m = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(2) + 1)));
            alarms.push_back({ h, m, msg, L"", en, 0 });
        }
    }
}

static void RefreshAlarmList() {
    if (!hListAlarms) return;
    SendMessageW(hListAlarms, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < alarms.size(); ++i) {
        std::wstring preview = alarms[ i ].message;
        std::replace(preview.begin(), preview.end(), L'\n', L' ');
        std::replace(preview.begin(), preview.end(), L'\r', L' ');

        const wchar_t* typeLabel = L"Normal";
        if (alarms[ i ].type == 1) typeLabel = L"Cita cerca";
        else if (alarms[ i ].type == 2) typeLabel = L"Cita lejos";

        wchar_t line[ 512 ];
        swprintf(line, 512, L"[%s] %02d:%02d (%s) - %s",
            alarms[ i ].enabled ? L"ON " : L"OFF",
            alarms[ i ].hour, alarms[ i ].minute,
            typeLabel, preview.c_str());
        SendMessageW(hListAlarms, LB_ADDSTRING, 0, (LPARAM)line);
    }
}

static LRESULT CALLBACK ManagerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        CreateWindowW(L"STATIC", L"Direcci\u00F3n de Casa (origen para autob\u00FAs / tranv\u00EDa):", WS_VISIBLE | WS_CHILD,
            15, 10, 420, 20, hwnd, NULL, NULL, NULL);

        hMgrEditHome = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", homeAddress.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL,
            15, 32, 345, 26, hwnd, (HMENU)ID_MGR_HOME, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Fijar Casa", WS_VISIBLE | WS_CHILD,
            368, 32, 104, 26, hwnd, (HMENU)ID_MGR_SAVEHOME, NULL, NULL);

        CreateWindowW(L"STATIC", L"Hora (HH : MM) y Tipo:", WS_VISIBLE | WS_CHILD,
            15, 70, 220, 20, hwnd, NULL, NULL, NULL);

        hMgrEditH = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"09",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            15, 94, 38, 26, hwnd, (HMENU)ID_MGR_H, NULL, NULL);
        SendMessageW(hMgrEditH, EM_SETLIMITTEXT, 2, 0);

        CreateWindowW(L"STATIC", L":", WS_VISIBLE | WS_CHILD | SS_CENTER,
            55, 96, 12, 22, hwnd, NULL, NULL, NULL);

        hMgrEditM = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"00",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            69, 94, 38, 26, hwnd, (HMENU)ID_MGR_M, NULL, NULL);
        SendMessageW(hMgrEditM, EM_SETLIMITTEXT, 2, 0);

        hMgrComboType = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST,
            118, 94, 130, 120, hwnd, (HMENU)ID_MGR_TYPE, NULL, NULL);
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Normal");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita cerca");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita lejos");
        SendMessageW(hMgrComboType, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"BUTTON", L"A\u00F1adir Alarma", WS_VISIBLE | WS_CHILD,
            342, 92, 130, 30, hwnd, (HMENU)ID_MGR_ADD, NULL, NULL);

        CreateWindowW(L"STATIC", L"Mensaje (o destino de la cita si es Cita cerca/lejos):", WS_VISIBLE | WS_CHILD,
            15, 130, 420, 20, hwnd, NULL, NULL, NULL);

        hMgrEditMsg = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Hospital Universitario Araba",
            WS_VISIBLE | WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
            15, 152, 457, 68, hwnd, (HMENU)ID_MGR_MSG, NULL, NULL);

        hListAlarms = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_VISIBLE | WS_CHILD | LBS_NOTIFY | WS_VSCROLL,
            15, 232, 457, 135, hwnd, (HMENU)ID_MGR_LIST, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Activar / Desactivar", WS_VISIBLE | WS_CHILD,
            15, 376, 145, 30, hwnd, (HMENU)ID_MGR_TOGGLE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Eliminar", WS_VISIBLE | WS_CHILD,
            168, 376, 95, 30, hwnd, (HMENU)ID_MGR_DEL, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Ruta Google Maps", WS_VISIBLE | WS_CHILD,
            271, 376, 201, 30, hwnd, (HMENU)ID_MGR_ROUTE, NULL, NULL);

        RefreshAlarmList();
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_MGR_SAVEHOME) {
            wchar_t bHome[ 256 ] = {};
            GetWindowTextW(hMgrEditHome, bHome, 256);
            homeAddress = bHome;
            SaveHomeAddressToFile();
            MessageBoxW(hwnd, L"Direcci\u00F3n de Casa guardada correctamente.", L"Casa fijada", MB_OK | MB_ICONINFORMATION);
        }
        else if (id == ID_MGR_ADD) {
            wchar_t bH[ 8 ] = {}, bM[ 8 ] = {}, bMsg[ 512 ] = {};
            GetWindowTextW(hMgrEditH, bH, 8);
            GetWindowTextW(hMgrEditM, bM, 8);
            GetWindowTextW(hMgrEditMsg, bMsg, 512);

            int h = (std::max)(0, (std::min)(23, _wtoi(bH)));
            int m = (std::max)(0, (std::min)(59, _wtoi(bM)));
            int tp = (int)SendMessageW(hMgrComboType, CB_GETCURSEL, 0, 0);
            std::wstring msg = bMsg;
            if (msg.empty()) msg = (tp == 0) ? L"Alarma" : L"M\u00E9dico";

            alarms.push_back({ h, m, msg, dest, true, tp });
            SaveAlarmsToFile();
            RefreshAlarmList();
            InvalidateRect(hMainWnd, NULL, FALSE);
        }
        else if (id == ID_MGR_TOGGLE) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                alarms[ sel ].enabled = !alarms[ sel ].enabled;
                SaveAlarmsToFile();
                RefreshAlarmList();
                SendMessageW(hListAlarms, LB_SETCURSEL, sel, 0);
                InvalidateRect(hMainWnd, NULL, FALSE);
            }
        }
        else if (id == ID_MGR_DEL) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                alarms.erase(alarms.begin() + sel);
                SaveAlarmsToFile();
                RefreshAlarmList();
                InvalidateRect(hMainWnd, NULL, FALSE);
            }
        }
        else if (id == ID_MGR_ROUTE) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                OpenGoogleMapsTransitRoute(alarms[ sel ].message);
            } else {
                wchar_t bMsg[ 512 ] = {};
                GetWindowTextW(hMgrEditMsg, bMsg, 512);
                OpenGoogleMapsTransitRoute(bMsg);
            }
        }
        break;
    }

    case WM_CLOSE:
        DestroyWindow(hwnd);
        hMgrWnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void RegisterAlarmManagerClass(HINSTANCE hInstance) {
    WNDCLASSW wcMgr = {};
    wcMgr.lpfnWndProc = ManagerProc;
    wcMgr.hInstance = hInstance;
    wcMgr.lpszClassName = L"AlarmManagerClass";
    wcMgr.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcMgr.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassW(&wcMgr);
}

void OpenAlarmManagerWindow(HWND parent) {
    if (!hMgrWnd) {
        hMgrWnd = CreateWindowExW(0, L"AlarmManagerClass", L"Administraci\u00F3n de Alarmas",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            CW_USEDEFAULT, CW_USEDEFAULT, 505, 455, parent, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMgrWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hMgrWnd);
    }
}
