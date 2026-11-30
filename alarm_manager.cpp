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
static HWND hMgrEditMsg = NULL;

#define ID_MGR_LIST    201
#define ID_MGR_H       202
#define ID_MGR_M       203
#define ID_MGR_MSG     204
#define ID_MGR_ADD     205
#define ID_MGR_TOGGLE  206
#define ID_MGR_DEL     207

static std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::string res(size - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &res[0], size, NULL, NULL);
    return res;
}

static std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    std::wstring res(size - 1, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &res[0], size);
    return res;
}

static std::wstring GetAlarmsFilePath() {
    wchar_t exePath[MAX_PATH] = L"";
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
             << a.hour << "|"
             << a.minute << "|"
             << WideToUtf8(a.message) << "\n";
    }
}

void LoadAlarmsFromFile() {
    alarms.clear();
    std::ifstream file(GetAlarmsFilePath(), std::ios::binary);
    if (!file.is_open()) {
        // Si no existe el archivo aún, crea una alarma de ejemplo y guarda
        alarms.push_back({ 9, 0, L"Es hora de aspirina", true });
        SaveAlarmsToFile();
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        size_t p1 = line.find('|');
        size_t p2 = line.find('|', p1 + 1);
        size_t p3 = line.find('|', p2 + 1);

        if (p1 != std::string::npos && p2 != std::string::npos && p3 != std::string::npos) {
            bool en = (std::stoi(line.substr(0, p1)) != 0);
            int h = std::stoi(line.substr(p1 + 1, p2 - p1 - 1));
            int m = std::stoi(line.substr(p2 + 1, p3 - p2 - 1));
            std::wstring msg = Utf8ToWide(line.substr(p3 + 1));
            alarms.push_back({ h, m, msg, en });
        }
    }
}

static void RefreshAlarmList() {
    if (!hListAlarms) return;
    SendMessageW(hListAlarms, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < alarms.size(); ++i) {
        wchar_t line[512];
        swprintf(line, 512, L"[%s]  %02d:%02d  -  %s",
            alarms[i].enabled ? L"ON " : L"OFF",
            alarms[i].hour, alarms[i].minute,
            alarms[i].message.c_str());
        SendMessageW(hListAlarms, LB_ADDSTRING, 0, (LPARAM)line);
    }
}

static LRESULT CALLBACK ManagerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        CreateWindowW(L"STATIC", L"Hora (HH : MM) y Mensaje de la alarma:", WS_VISIBLE | WS_CHILD,
            15, 12, 350, 20, hwnd, NULL, NULL, NULL);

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

        hMgrEditMsg = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Es hora de aspirina",
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL,
            118, 36, 265, 26, hwnd, (HMENU)ID_MGR_MSG, NULL, NULL);

        CreateWindowW(L"BUTTON", L"A\u00F1adir", WS_VISIBLE | WS_CHILD,
            392, 36, 80, 26, hwnd, (HMENU)ID_MGR_ADD, NULL, NULL);

        hListAlarms = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_VISIBLE | WS_CHILD | LBS_NOTIFY | LBS_VSCROLL,
            15, 75, 457, 175, hwnd, (HMENU)ID_MGR_LIST, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Activar / Desactivar", WS_VISIBLE | WS_CHILD,
            15, 260, 150, 30, hwnd, (HMENU)ID_MGR_TOGGLE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Eliminar seleccionada", WS_VISIBLE | WS_CHILD,
            175, 260, 160, 30, hwnd, (HMENU)ID_MGR_DEL, NULL, NULL);

        RefreshAlarmList();
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_MGR_ADD) {
            wchar_t bH[8] = {}, bM[8] = {}, bMsg[256] = {};
            GetWindowTextW(hMgrEditH, bH, 8);
            GetWindowTextW(hMgrEditM, bM, 8);
            GetWindowTextW(hMgrEditMsg, bMsg, 256);

            int h = (std::max)(0, (std::min)(23, _wtoi(bH)));
            int m = (std::max)(0, (std::min)(59, _wtoi(bM)));
            std::wstring msg = bMsg;
            if (msg.empty()) msg = L"Alarma";

            // Evitar el carácter '|' para no romper el formato del .txt
            std::replace(msg.begin(), msg.end(), L'|', L'-');

            alarms.push_back({ h, m, msg, true });
            SaveAlarmsToFile();
            RefreshAlarmList();
            InvalidateRect(hMainWnd, NULL, FALSE);
        }
        else if (id == ID_MGR_TOGGLE) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                alarms[sel].enabled = !alarms[sel].enabled;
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
            CW_USEDEFAULT, CW_USEDEFAULT, 505, 340, parent, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMgrWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hMgrWnd);
    }
}
