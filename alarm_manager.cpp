#include <ctime>
#include "map_viewer.h"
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
static HWND hMgrComboDest = NULL;
static HWND hMgrEditMsg = NULL;
static std::vector<std::wstring> savedDestinations;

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
#define ID_MGR_DEST     212
#define ID_MGR_GCAL     213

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

static std::wstring TrimWString(const std::wstring& s) {
    size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return L"";
    size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

static std::wstring UrlEncodeUtf8(const std::wstring& wstr) {
    std::string utf8 = WideToUtf8(wstr);
    std::wstring encoded;
    wchar_t hexBuf[8] = {};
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

static long long GetNextAlarmUnixTimestamp(int targetHour, int targetMinute) {
    std::time_t now = std::time(nullptr);
    std::tm localTm = {};
    localtime_s(&localTm, &now);

    int nowMins = localTm.tm_hour * 60 + localTm.tm_min;
    int targetMins = targetHour * 60 + targetMinute;

    localTm.tm_hour = targetHour;
    localTm.tm_min = targetMinute;
    localTm.tm_sec = 0;

    std::time_t wallClockTs = _mkgmtime(&localTm);
    if (targetMins <= nowMins) {
        wallClockTs += 86400;
    }
    return (long long)wallClockTs;
}

void UpdateAlarmTravelTime(int alarmIndex, int minutes) {
    if (alarmIndex >= 0 && alarmIndex < (int)alarms.size()) {
        alarms.at(alarmIndex).travelMinutes = minutes;
        SaveAlarmsToFile();
        if (hMgrWnd) {
            SendMessageW(hMgrWnd, WM_USER + 1, 0, 0);
        }
    }
}

void OpenGoogleCalendarEvent(const AlarmItem& item) {
    std::time_t now = std::time(nullptr);
    std::tm startTm = {};
    localtime_s(&startTm, &now);

    int nowMins = startTm.tm_hour * 60 + startTm.tm_min;
    int targetMins = item.hour * 60 + item.minute;

    startTm.tm_hour = item.hour;
    startTm.tm_min = item.minute;
    startTm.tm_sec = 0;

    std::time_t startEpoch = std::mktime(&startTm);
    if (targetMins <= nowMins) {
        startEpoch += 86400;
        localtime_s(&startTm, &startEpoch);
    }

    std::time_t endEpoch = startEpoch + 3600;
    std::tm endTm = {};
    localtime_s(&endTm, &endEpoch);

    wchar_t startBuf[32] = {}, endBuf[32] = {};
    swprintf(startBuf, 32, L"%04d%02d%02dT%02d%02d00",
        startTm.tm_year + 1900, startTm.tm_mon + 1, startTm.tm_mday, startTm.tm_hour, startTm.tm_min);
    swprintf(endBuf, 32, L"%04d%02d%02dT%02d%02d00",
        endTm.tm_year + 1900, endTm.tm_mon + 1, endTm.tm_mday, endTm.tm_hour, endTm.tm_min);

    std::wstring title = (item.type >= 1 && !item.destination.empty())
        ? (L"Cita: " + item.destination)
        : item.message;

    std::wstring details = item.message;
    if (item.type >= 1 && item.travelMinutes > 0) {
        wchar_t extra[128] = {};
        swprintf(extra, 128, L"\nTrayecto estimado en bus: ~%d min", item.travelMinutes);
        details += extra;
    }

    std::wstring url = L"https://";
    url += L"calendar.";
    url += L"google.";
    url += L"com/calendar/render?action=TEMPLATE";
    url += L"&text=" + UrlEncodeUtf8(title);
    url += L"&dates=" + std::wstring(startBuf) + L"/" + std::wstring(endBuf);
    if (!item.destination.empty()) {
        url += L"&location=" + UrlEncodeUtf8(item.destination);
    }
    if (!details.empty()) {
        url += L"&details=" + UrlEncodeUtf8(details);
    }

    ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
}
void OpenGoogleMapsTransitRoute(const std::wstring& destination, int arrivalHour, int arrivalMinute, int alarmIndex) {
    std::wstring destClean = TrimWString(destination);
    if (destClean.empty()) {
        MessageBoxW(NULL, L"Escribe o elige un destino primero.", L"Falta destino", MB_OK | MB_ICONWARNING);
        return;
    }

    std::wstring homeClean = TrimWString(homeAddress);
    std::wstring originEnc = homeClean.empty() ? L"" : UrlEncodeUtf8(homeClean);
    std::wstring destEnc = UrlEncodeUtf8(destClean);

    std::wstring url = L"https://";
    url += L"www.";
    url += L"google.";
    url += L"com/maps/dir/";
    url += originEnc + L"/" + destEnc + L"/";

    if (arrivalHour >= 0 && arrivalHour <= 23 && arrivalMinute >= 0 && arrivalMinute <= 59) {
        long long ts = GetNextAlarmUnixTimestamp(arrivalHour, arrivalMinute);
        wchar_t dataBuf[128] = {};
        swprintf(dataBuf, 128, L"data=!4m6!4m5!2m3!6e1!7e2!8j%lld!3e3", ts);
        url += dataBuf;
    } else {
        url += L"data=!4m2!4m1!3e3";
    }

    ShowMapWebView(hMainWnd, url, alarmIndex);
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

static std::wstring EscapeText(std::wstring s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\r') continue;
        if (c == L'\n') out += L"\\n";
        else if (c == L'|') out += L'-';
        else out += c;
    }
    return out;
}

static std::wstring UnescapeText(const std::wstring& s) {
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s.at(i) == L'\\' && i + 1 < s.size() && s.at(i + 1) == L'n') {
            out += L'\n';
            i++;
        } else {
            out += s.at(i);
        }
    }
    return out;
}

void SaveHomeAddressToFile() {
    std::ofstream file(GetExeDirFile(L"config.txt"), std::ios::binary);
    if (!file.is_open()) return;
    file << WideToUtf8(homeAddress) << "\n";
}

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
             << WideToUtf8(EscapeText(a.destination)) << "|"
             << WideToUtf8(EscapeText(a.message)) << "|" << a.travelMinutes << "\n";
    }
}

void LoadConfigAndAlarms() {
    LoadDestinations();

    std::ifstream cfg(GetExeDirFile(L"config.txt"), std::ios::binary);
    if (cfg.is_open()) {
        std::string line;
        if (std::getline(cfg, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            homeAddress = TrimWString(Utf8ToWide(line));
        }
    }

    alarms.clear();
    std::ifstream file(GetExeDirFile(L"alarmas.txt"), std::ios::binary);
    if (!file.is_open()) {
        alarms.push_back({ 9, 0, L"Es hora de aspirina", L"", true, 0, 0 });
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

        if (sep.size() >= 6) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int tp = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int h = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            int m = std::stoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1));
            std::wstring dest = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1, sep.at(4) - sep.at(3) - 1)));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(4) + 1, sep.at(5) - sep.at(4) - 1)));
            int trav = std::stoi(line.substr(sep.at(5) + 1));
            alarms.push_back({ h, m, msg, dest, en, tp, trav });
        } else if (sep.size() == 5) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int tp = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int h = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            int m = std::stoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1));
            std::wstring dest = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1, sep.at(4) - sep.at(3) - 1)));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(4) + 1)));
            alarms.push_back({ h, m, msg, dest, en, tp, 30 });
        } else if (sep.size() == 4) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int tp = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int h = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            int m = std::stoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1)));
            alarms.push_back({ h, m, msg, (tp > 0 ? msg : L""), en, tp, 30 });
        } else if (sep.size() == 3) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int h = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int m = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(2) + 1)));
            alarms.push_back({ h, m, msg, L"", en, 0, 0 });
        }
    }
}
static void RefreshAlarmList() {
    if (!hListAlarms) return;
    SendMessageW(hListAlarms, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < alarms.size(); ++i) {
        std::wstring preview = alarms.at(i).message;
        std::replace(preview.begin(), preview.end(), L'\n', L' ');
        std::replace(preview.begin(), preview.end(), L'\r', L' ');

        const wchar_t* typeLabel = L"Normal";
        if (alarms.at(i).type == 1) typeLabel = L"Cita cerca";
        else if (alarms.at(i).type == 2) typeLabel = L"Cita lejos";

        wchar_t line[512] = {};
        if (alarms.at(i).type > 0 && !alarms.at(i).destination.empty()) {
            swprintf(line, 512, L"[%s] %02d:%02d (%s, bus ~%d min -> %s) - %s",
                alarms.at(i).enabled ? L"ON " : L"OFF",
                alarms.at(i).hour, alarms.at(i).minute,
                typeLabel, alarms.at(i).travelMinutes, alarms.at(i).destination.c_str(), preview.c_str());
        } else {
            swprintf(line, 512, L"[%s] %02d:%02d (%s) - %s",
                alarms.at(i).enabled ? L"ON " : L"OFF",
                alarms.at(i).hour, alarms.at(i).minute,
                typeLabel, preview.c_str());
        }
        SendMessageW(hListAlarms, LB_ADDSTRING, 0, (LPARAM)line);
    }
}

static LRESULT CALLBACK ManagerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        CreateWindowW(L"STATIC", L"Direcci\u00F3n de Casa (obligatoria para calcular ruta):", WS_VISIBLE | WS_CHILD,
            15, 10, 420, 20, hwnd, NULL, NULL, NULL);

        hMgrEditHome = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", homeAddress.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL,
            15, 32, 345, 26, hwnd, (HMENU)ID_MGR_HOME, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Fijar Casa", WS_VISIBLE | WS_CHILD,
            368, 32, 104, 26, hwnd, (HMENU)ID_MGR_SAVEHOME, NULL, NULL);

        CreateWindowW(L"STATIC", L"Hora (HH : MM) y Tipo:", WS_VISIBLE | WS_CHILD,
            15, 68, 220, 20, hwnd, NULL, NULL, NULL);

        hMgrEditH = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"09",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            15, 92, 38, 26, hwnd, (HMENU)ID_MGR_H, NULL, NULL);
        SendMessageW(hMgrEditH, EM_SETLIMITTEXT, 2, 0);

        CreateWindowW(L"STATIC", L":", WS_VISIBLE | WS_CHILD | SS_CENTER,
            55, 94, 12, 22, hwnd, NULL, NULL, NULL);

        hMgrEditM = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"00",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            69, 92, 38, 26, hwnd, (HMENU)ID_MGR_M, NULL, NULL);
        SendMessageW(hMgrEditM, EM_SETLIMITTEXT, 2, 0);

        hMgrComboType = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST,
            118, 92, 130, 120, hwnd, (HMENU)ID_MGR_TYPE, NULL, NULL);
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Normal");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita cerca");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita lejos");
        SendMessageW(hMgrComboType, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"BUTTON", L"A\u00F1adir Alarma", WS_VISIBLE | WS_CHILD,
            342, 90, 130, 30, hwnd, (HMENU)ID_MGR_ADD, NULL, NULL);

        CreateWindowW(L"STATIC", L"Destino (elige de tu historial o escribe cualquier direcci\u00F3n):", WS_VISIBLE | WS_CHILD,
            15, 128, 440, 20, hwnd, NULL, NULL, NULL);

        LoadDestinations();
        hMgrComboDest = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL,
            15, 150, 457, 180, hwnd, (HMENU)ID_MGR_DEST, NULL, NULL);
        for (const auto& d : savedDestinations) {
            SendMessageW(hMgrComboDest, CB_ADDSTRING, 0, (LPARAM)d.c_str());
        }
        if (!savedDestinations.empty()) {
            SendMessageW(hMgrComboDest, CB_SETCURSEL, (WPARAM)(savedDestinations.size() - 1), 0);
        }
        EnableWindow(hMgrComboDest, TRUE);

        CreateWindowW(L"STATIC", L"Texto del aviso (notas adicionales):", WS_VISIBLE | WS_CHILD,
            15, 184, 420, 20, hwnd, NULL, NULL, NULL);

        hMgrEditMsg = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Es hora de aspirina",
            WS_VISIBLE | WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
            15, 206, 457, 56, hwnd, (HMENU)ID_MGR_MSG, NULL, NULL);

        hListAlarms = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_VISIBLE | WS_CHILD | LBS_NOTIFY | WS_VSCROLL,
            15, 272, 457, 125, hwnd, (HMENU)ID_MGR_LIST, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Activar / Desactivar", WS_VISIBLE | WS_CHILD,
            15, 406, 145, 30, hwnd, (HMENU)ID_MGR_TOGGLE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Eliminar", WS_VISIBLE | WS_CHILD,
            168, 406, 95, 30, hwnd, (HMENU)ID_MGR_DEL, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Ruta Bus", WS_VISIBLE | WS_CHILD,
            271, 406, 96, 30, hwnd, (HMENU)ID_MGR_ROUTE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"G. Calendar", WS_VISIBLE | WS_CHILD,
            373, 406, 99, 30, hwnd, (HMENU)ID_MGR_GCAL, NULL, NULL);

        RefreshAlarmList();
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == ID_MGR_TYPE && code == CBN_SELCHANGE) {
            int tp = (int)SendMessageW(hMgrComboType, CB_GETCURSEL, 0, 0);
            EnableWindow(hMgrComboDest, tp > 0);
        }
        else if (id == ID_MGR_SAVEHOME) {
            wchar_t bHome[256] = {};
            GetWindowTextW(hMgrEditHome, bHome, 256);
            std::wstring trimmed = TrimWString(bHome);
            if (trimmed.empty()) {
                MessageBoxW(hwnd, L"No puedes fijar una direcci\u00F3n de Casa en blanco.\nEscribe tu calle y ciudad.", L"Direcci\u00F3n vac\u00EDa", MB_OK | MB_ICONWARNING);
            } else {
                homeAddress = trimmed;
                SetWindowTextW(hMgrEditHome, homeAddress.c_str());
                SaveHomeAddressToFile();
                MessageBoxW(hwnd, L"Direcci\u00F3n de Casa guardada correctamente.", L"Casa fijada", MB_OK | MB_ICONINFORMATION);
            }
        }
        else if (id == ID_MGR_ADD) {
            wchar_t bH[8] = {}, bM[8] = {}, bMsg[512] = {}, bDest[256] = {};
            GetWindowTextW(hMgrEditH, bH, 8);
            GetWindowTextW(hMgrEditM, bM, 8);
            GetWindowTextW(hMgrEditMsg, bMsg, 512);
            GetWindowTextW(hMgrComboDest, bDest, 256);

            int h = (std::max)(0, (std::min)(23, _wtoi(bH)));
            int m = (std::max)(0, (std::min)(59, _wtoi(bM)));
            int tp = (int)SendMessageW(hMgrComboType, CB_GETCURSEL, 0, 0);
            std::wstring dest = TrimWString(bDest);
            std::wstring msg = TrimWString(bMsg);

            if (tp > 0 && dest.empty()) {
                MessageBoxW(hwnd, L"Para una alarma de Cita debes elegir o escribir un Destino.", L"Falta destino", MB_OK | MB_ICONWARNING);
                break;
            }
            if (msg.empty()) {
                msg = (tp == 0) ? L"Alarma" : dest;
            }

            if (tp > 0) {
                AddAndSaveDestination(dest);
                SendMessageW(hMgrComboDest, CB_RESETCONTENT, 0, 0);
                for (const auto& d : savedDestinations) {
                    SendMessageW(hMgrComboDest, CB_ADDSTRING, 0, (LPARAM)d.c_str());
                }
                SetWindowTextW(hMgrComboDest, dest.c_str());
            }

            alarms.push_back({ h, m, msg, dest, true, tp, 30 });
            if (tp > 0) { OpenGoogleMapsTransitRoute(dest, h, m, (int)alarms.size() - 1); }
            SaveAlarmsToFile();
            RefreshAlarmList();
            InvalidateRect(hMainWnd, NULL, FALSE);
        }
        else if (id == ID_MGR_TOGGLE) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                alarms.at(sel).enabled = !alarms.at(sel).enabled;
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
        else if (id == ID_MGR_GCAL) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                OpenGoogleCalendarEvent(alarms.at(sel));
            } else {
                wchar_t bH[8] = {}, bM[8] = {}, bMsg[512] = {}, bDest[256] = {};
                GetWindowTextW(hMgrEditH, bH, 8);
                GetWindowTextW(hMgrEditM, bM, 8);
                GetWindowTextW(hMgrEditMsg, bMsg, 512);
                GetWindowTextW(hMgrComboDest, bDest, 256);
                int h = (std::max)(0, (std::min)(23, _wtoi(bH)));
                int m = (std::max)(0, (std::min)(59, _wtoi(bM)));
                int tp = (int)SendMessageW(hMgrComboType, CB_GETCURSEL, 0, 0);
                std::wstring dest = TrimWString(bDest);
                std::wstring msg = TrimWString(bMsg);
                if (msg.empty()) msg = (tp == 0) ? L"Alarma" : dest;
                AlarmItem temp = { h, m, msg, dest, true, tp, 30 };
                OpenGoogleCalendarEvent(temp);
            }
        }
        else if (id == ID_MGR_ROUTE) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size() && !alarms.at(sel).destination.empty()) {
                OpenGoogleMapsTransitRoute(alarms.at(sel).destination, alarms.at(sel).hour, alarms.at(sel).minute, sel);
            } else {
                wchar_t bH[8] = {}, bM[8] = {}, bDest[256] = {};
                GetWindowTextW(hMgrEditH, bH, 8);
                GetWindowTextW(hMgrEditM, bM, 8);
                GetWindowTextW(hMgrComboDest, bDest, 256);
                int h = (std::max)(0, (std::min)(23, _wtoi(bH)));
                int m = (std::max)(0, (std::min)(59, _wtoi(bM)));

                AddAndSaveDestination(bDest);
                SendMessageW(hMgrComboDest, CB_RESETCONTENT, 0, 0);
                for (const auto& d : savedDestinations) {
                    SendMessageW(hMgrComboDest, CB_ADDSTRING, 0, (LPARAM)d.c_str());
                }
                SetWindowTextW(hMgrComboDest, bDest);
                OpenGoogleMapsTransitRoute(bDest, h, m);
            }
        }
        break;
    }

    case WM_USER + 1:
        RefreshAlarmList();
        return 0;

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
            CW_USEDEFAULT, CW_USEDEFAULT, 505, 485, parent, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMgrWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hMgrWnd);
    }
}