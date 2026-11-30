#include "alarm_manager.h"
#include <fstream>
#include <sstream>
#include <cstdio>
#include <algorithm>

std::vector<AlarmItem> alarms;
HWND hMgrWnd = NULL;

static HWND hListAlarms = NULL;
static HWND hMgrEditH = NULL;
static HWND hMgrEditM = NULL;
static HWND hMgrComboType = NULL;
static HWND hMgrEditMsg = NULL;

#define ID_MGR_LIST    201
#define ID_MGR_H       202
#define ID_MGR_M       203
#define ID_MGR_MSG     204
#define ID_MGR_ADD     205
#define ID_MGR_TOGGLE  206
#define ID_MGR_DEL     207
#define ID_MGR_TYPE    208

static std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::string res(size - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &res[ 0 ], size, NULL, NULL);
    return res;
}

static std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    std::wstring res(size - 1, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &res[ 0 ], size);
    return res;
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

static std::wstring GetAlarmsFilePath() {
    wchar_t exePath[ MAX_PATH ] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring path(exePath);
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return path.substr(0, pos + 1) + L"alarmas.txt";
    }
    return L"alarmas.txt";
}

void SaveAlarmsToFile() {
    std::ofstream file(GetAlarmsFilePath(), std::ios::binary);
    if (!file.is_open()) return;

    for (const auto& a : alarms) {
        file << (a.enabled ? 1 : 0) << "|"
             << a.type << "|"
             << a.hour << "|"
             << a.minute << "|"
             << WideToUtf8(EscapeNewlines(a.message)) << "\n";
    }
}

void LoadAlarmsFromFile() {
    alarms.clear();
    std::ifstream file(GetAlarmsFilePath(), std::ios::binary);
    if (!file.is_open()) {
        alarms.push_back({ 9, 0, L"Es hora de aspirina", true, 0 });
        SaveAlarmsToFile();
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        std::vector<size_t> sep;
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[ i ] == '|') sep.push_back(i);
        }

        if (sep.size() >= 4) {
            bool en = (std::stoi(line.substr(0, sep[ 0 ])) != 0);
            int tp = std::stoi(line.substr(sep[ 0 ] + 1, sep[ 1 ] - sep[ 0 ] - 1));
            int h = std::stoi(line.substr(sep[ 1 ] + 1, sep[ 2 ] - sep[ 1 ] - 1));
            int m = std::stoi(line.substr(sep[ 2 ] + 1, sep[ 3 ] - sep[ 2 ] - 1));
            std::wstring msg = UnescapeNewlines(Utf8ToWide(line.substr(sep[ 3 ] + 1)));
            alarms.push_back({ h, m, msg, en, tp });
        } else if (sep.size() == 3) {
            // Compatibilidad con alarmas.txt antiguo
            bool en = (std::stoi(line.substr(0, sep[ 0 ])) != 0);
            int h = std::stoi(line.substr(sep[ 0 ] + 1, sep[ 1 ] - sep[ 0 ] - 1));
            int m = std::stoi(line.substr(sep[ 1 ] + 1, sep[ 2 ] - sep[ 1 ] - 1));
            std::wstring msg = UnescapeNewlines(Utf8ToWide(line.substr(sep[ 2 ] + 1)));
            alarms.push_back({ h, m, msg, en, 0 });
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
        CreateWindowW(L"STATIC", L"Hora (HH : MM) y Tipo:", WS_VISIBLE | WS_CHILD,
            15, 12, 220, 20, hwnd, NULL, NULL, NULL);

        hMgrEditH = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"09",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            15, 36, 38, 26, hwnd, (HMENU)ID_MGR_H, NULL, NULL);
        SendMessageW(hMgrEditH, EM_SETLIMITTEXT, 2, 0);

        CreateWindowW(L"STATIC", L":", WS_VISIBLE | WS_CHILD | SS_CENTER,
            55, 38, 12, 22, hwnd, NULL, NULL, NULL);

        hMgrEditM = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"00",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            69, 36, 38, 26, hwnd, (HMENU)ID_MGR_M, NULL, NULL);
        SendMessageW(hMgrEditM, EM_SETLIMITTEXT, 2, 0);

        hMgrComboType = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST,
            118, 36, 130, 120, hwnd, (HMENU)ID_MGR_TYPE, NULL, NULL);
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Normal");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita cerca");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita lejos");
        SendMessageW(hMgrComboType, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"BUTTON", L"A\u00F1adir Alarma", WS_VISIBLE | WS_CHILD,
            342, 34, 130, 30, hwnd, (HMENU)ID_MGR_ADD, NULL, NULL);

        CreateWindowW(L"STATIC", L"Mensaje (o lugar de la cita si es Cita cerca/lejos):", WS_VISIBLE | WS_CHILD,
            15, 72, 420, 20, hwnd, NULL, NULL, NULL);

        hMgrEditMsg = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Es hora de aspirina",
            WS_VISIBLE | WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
            15, 95, 457, 75, hwnd, (HMENU)ID_MGR_MSG, NULL, NULL);

        hListAlarms = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_VISIBLE | WS_CHILD | LBS_NOTIFY | WS_VSCROLL,
            15, 182, 457, 145, hwnd, (HMENU)ID_MGR_LIST, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Activar / Desactivar", WS_VISIBLE | WS_CHILD,
            15, 336, 155, 30, hwnd, (HMENU)ID_MGR_TOGGLE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Eliminar seleccionada", WS_VISIBLE | WS_CHILD,
            180, 336, 165, 30, hwnd, (HMENU)ID_MGR_DEL, NULL, NULL);

        RefreshAlarmList();
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_MGR_ADD) {
            wchar_t bH[ 8 ] = {}, bM[ 8 ] = {}, bMsg[ 512 ] = {};
            GetWindowTextW(hMgrEditH, bH, 8);
            GetWindowTextW(hMgrEditM, bM, 8);
            GetWindowTextW(hMgrEditMsg, bMsg, 512);

            int h = (std::max)(0, (std::min)(23, _wtoi(bH)));
            int m = (std::max)(0, (std::min)(59, _wtoi(bM)));
            int tp = (int)SendMessageW(hMgrComboType, CB_GETCURSEL, 0, 0);
            std::wstring msg = bMsg;
            if (msg.empty()) msg = (tp == 0) ? L"Alarma" : L"M\u00E9dico";

            alarms.push_back({ h, m, msg, true, tp });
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
            CW_USEDEFAULT, CW_USEDEFAULT, 505, 415, parent, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMgrWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hMgrWnd);
    }
}
