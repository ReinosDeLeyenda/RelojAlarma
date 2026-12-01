#include "group_editor.h"
#include "alarm_manager.h"
#include "map_viewer.h"
#include <commdlg.h>
#include <shellapi.h>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <ctime>
#include <algorithm>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comdlg32.lib")

std::vector<AlarmItem> alarms;
std::vector<MedGroup> libraryGroups;
std::wstring homeAddress = L"";
HWND hMgrWnd = NULL;

static HWND hListAlarms = NULL;
static HWND hMgrEditHome = NULL;
static HWND hMgrEditH = NULL;
static HWND hMgrEditM = NULL;
static HWND hMgrComboType = NULL;
static HWND hMgrComboDest = NULL;
static HWND hMgrEditMsg = NULL;
static HWND hMgrLblPhotos = NULL;
static std::vector<std::wstring> savedDestinations;
static std::vector<MedGroup> pendingGroups;
static int editingIndex = -1;
static HWND hMgrBtnAdd = NULL;
static HWND hMgrBtnCancelEdit = NULL;
static HWND hMgrComboSnd = NULL;
static HWND hMgrBtnSndFile = NULL;
static std::wstring pendingSoundPath = L"";
static HWND hMgrComboCopy = NULL;
static std::vector<int> copySourceIndices;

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
#define ID_MGR_PHOTOS   214
#define ID_MGR_CLRGRP   215
#define ID_MGR_EDIT     216
#define ID_MGR_COPYSRC  217
#define ID_MGR_COPYBTN  218
#define ID_MGR_TESTSEL  219
#define ID_MGR_CANCELED 220
#define ID_MGR_SNDMODE  221
#define ID_MGR_SNDFILE  222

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

    int durSec = (item.type == 1) ? 3600 : 300;
    std::time_t endEpoch = startEpoch + durSec;
    std::tm endTm = {};
    localtime_s(&endTm, &endEpoch);

    wchar_t startBuf[32] = {}, endBuf[32] = {};
    swprintf(startBuf, 32, L"%04d%02d%02dT%02d%02d00",
        startTm.tm_year + 1900, startTm.tm_mon + 1, startTm.tm_mday, startTm.tm_hour, startTm.tm_min);
    swprintf(endBuf, 32, L"%04d%02d%02dT%02d%02d00",
        endTm.tm_year + 1900, endTm.tm_mon + 1, endTm.tm_mday, endTm.tm_hour, endTm.tm_min);

    std::wstring title = item.message;
    if (item.type == 1 && !item.destination.empty()) {
        title = L"Cita: " + item.destination;
    } else if (item.type == 2) {
        title = L"Medicina: " + item.message;
    }

    std::wstring details = item.message;
    if (item.type == 1 && item.travelMinutes > 0) {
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
    if (item.type == 1 && !item.destination.empty()) {
        url += L"&location=" + UrlEncodeUtf8(item.destination);
    }
    if (!details.empty()) {
        url += L"&details=" + UrlEncodeUtf8(details);
    }

    ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void OpenNearbyPharmacies(bool onlyOpen) {
    std::wstring homeClean = TrimWString(homeAddress);
    std::wstring url = L"https://";
    url += L"www.";
    url += L"google.";
    url += L"com/maps/search/";
    std::wstring q = onlyOpen ? L"farmacias abiertas ahora" : L"farmacias";
    if (!homeClean.empty()) {
        q += L" cerca de " + homeClean;
    } else {
        q += L" cercanas";
    }
    url += UrlEncodeUtf8(q);
    ShowMapWebView(hMainWnd, url, -1, true);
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
    wchar_t exePath[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring path(exePath);
    size_t pos = path.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? (path.substr(0, pos + 1) + filename) : filename;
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

static std::wstring JoinGroups(const std::vector<MedGroup>& groups) {
    std::wstring out;
    for (size_t i = 0; i < groups.size(); ++i) {
        if (i > 0) out += L";";
        std::wstring cleanName = groups.at(i).name;
        std::replace(cleanName.begin(), cleanName.end(), L'^', L' ');
        std::replace(cleanName.begin(), cleanName.end(), L';', L' ');
        out += cleanName + L"^";
        for (size_t p = 0; p < groups.at(i).photos.size(); ++p) {
            if (p > 0) out += L"*";
            out += groups.at(i).photos.at(p);
        }
    }
    return out;
}

static std::vector<MedGroup> SplitGroups(const std::wstring& joined) {
    std::vector<MedGroup> res;
    if (joined.empty()) return res;
    size_t start = 0;
    while (true) {
        size_t pos = joined.find(L';', start);
        std::wstring token = (pos == std::wstring::npos) ? joined.substr(start) : joined.substr(start, pos - start);
        token = TrimWString(token);
        if (!token.empty()) {
            size_t hat = token.find(L'^');
            std::wstring gName = (hat != std::wstring::npos) ? token.substr(0, hat) : L"";
            std::wstring pList = (hat != std::wstring::npos) ? token.substr(hat + 1) : token;
            std::vector<std::wstring> photos;
            size_t pStart = 0;
            while (!pList.empty()) {
                size_t star = pList.find(L'*', pStart);
                std::wstring item = (star == std::wstring::npos) ? pList.substr(pStart) : pList.substr(pStart, star - pStart);
                item = TrimWString(item);
                if (!item.empty()) photos.push_back(item);
                if (star == std::wstring::npos) break;
                pStart = star + 1;
            }
            res.push_back({ gName, photos });
        }
        if (pos == std::wstring::npos) break;
        start = pos + 1;
    }
    return res;
}

void SaveHomeAddressToFile() {
    std::ofstream file(GetExeDirFile(L"config.txt"), std::ios::binary);
    if (file.is_open()) file << WideToUtf8(homeAddress) << "\n";
}

static void LoadDestinations() {
    savedDestinations.clear();
    std::ifstream file(GetExeDirFile(L"destinos.txt"), std::ios::binary);
    if (!file.is_open()) return;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::wstring d = TrimWString(Utf8ToWide(line));
        if (!d.empty()) savedDestinations.push_back(d);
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
    if (file.is_open()) {
        for (const auto& d : savedDestinations) file << WideToUtf8(d) << "\n";
    }
}

void SaveLibraryGroupsToFile() {
    std::ofstream file(GetExeDirFile(L"medicinas.txt"), std::ios::binary);
    if (!file.is_open()) return;
    file << WideToUtf8(EscapeText(JoinGroups(libraryGroups))) << "\n";
}

static void LoadLibraryGroupsFromFile() {
    libraryGroups.clear();
    std::ifstream file(GetExeDirFile(L"medicinas.txt"), std::ios::binary);
    if (file.is_open()) {
        std::string line;
        if (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            libraryGroups = SplitGroups(UnescapeText(Utf8ToWide(line)));
        }
    }
    for (const auto& al : alarms) {
        for (const auto& ag : al.medGroups) {
            bool found = false;
            for (const auto& lg : libraryGroups) {
                if (lg.name == ag.name && lg.photos == ag.photos) { found = true; break; }
            }
            if (!found) libraryGroups.push_back(ag);
        }
    }
}
void SaveAlarmsToFile() {
    std::ofstream file(GetExeDirFile(L"alarmas.txt"), std::ios::binary);
    if (!file.is_open()) return;
    for (const auto& a : alarms) {
        file << (a.enabled ? 1 : 0) << "|" << a.type << "|" << a.hour << "|" << a.minute << "|"
             << WideToUtf8(EscapeText(a.destination)) << "|" << WideToUtf8(EscapeText(a.message)) << "|"
             << a.travelMinutes << "|" << WideToUtf8(EscapeText(JoinGroups(a.medGroups))) << "|" << a.soundMode << "|" << WideToUtf8(EscapeText(a.soundPath)) << "\n";
    }
}

void UpdateAlarmTravelTime(int alarmIndex, int minutes) {
    if (alarmIndex >= 0 && alarmIndex < (int)alarms.size()) {
        alarms.at(alarmIndex).travelMinutes = minutes;
        SaveAlarmsToFile();
        if (hMgrWnd) SendMessageW(hMgrWnd, WM_USER + 1, 0, 0);
    }
}

static int SafeStoi(const std::string& s, int defVal = 0) {
    if (s.empty()) return defVal;
    try { return std::stoi(s); } catch (...) { return defVal; }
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
        alarms.push_back({ 9, 0, L"Es hora de aspirina", L"", true, 2, 0, {}, 0, L"" });
        SaveAlarmsToFile();
        return;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<size_t> sep;
        for (size_t i = 0; i < line.size(); ++i) if (line.at(i) == '|') sep.push_back(i);
                if (sep.size() >= 8) {
            bool en = (SafeStoi(line.substr(0, sep.at(0)), 1) != 0);
            int tp = SafeStoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1), 0);
            int h = SafeStoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1), 9);
            int m = SafeStoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1), 0);
            std::wstring dest = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1, sep.at(4) - sep.at(3) - 1)));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(4) + 1, sep.at(5) - sep.at(4) - 1)));
            int trav = SafeStoi(line.substr(sep.at(5) + 1, sep.at(6) - sep.at(5) - 1), 0);
            std::wstring rawPhotos = line.substr(sep.at(6) + 1, sep.at(7) - sep.at(6) - 1);
            std::vector<MedGroup> photos = SplitGroups(UnescapeText(Utf8ToWide(rawPhotos)));
            int sMode = SafeStoi(line.substr(sep.at(7) + 1, sep.at(8) - sep.at(7) - 1), 0);
            std::wstring sPath = UnescapeText(Utf8ToWide(line.substr(sep.at(8) + 1)));
            alarms.push_back({ h, m, msg, dest, en, tp, trav, photos, sMode, sPath });
        } else if (sep.size() >= 6) {
            bool en = (SafeStoi(line.substr(0, sep.at(0)), 1) != 0);
            int tp = SafeStoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1), 0);
            int h = SafeStoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1), 9);
            int m = SafeStoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1), 0);
            std::wstring dest = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1, sep.at(4) - sep.at(3) - 1)));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(4) + 1, sep.at(5) - sep.at(4) - 1)));
            int trav = SafeStoi(line.substr(sep.at(5) + 1), 0);
            alarms.push_back({ h, m, msg, dest, en, tp, trav, {}, 0, L"" });
        } else if (sep.size() >= 4) {
            bool en = (SafeStoi(line.substr(0, sep.at(0)), 1) != 0);
            int tp = SafeStoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1), 0);
            int h = SafeStoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1), 9);
            int m = SafeStoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1), 0);
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1)));
            alarms.push_back({ h, m, msg, L"", en, tp, 0, {}, 0, L"" });
        } else if (sep.size() >= 5) {
            bool en = (std::stoi(line.substr(0, sep.at(0))) != 0);
            int tp = std::stoi(line.substr(sep.at(0) + 1, sep.at(1) - sep.at(0) - 1));
            int h = std::stoi(line.substr(sep.at(1) + 1, sep.at(2) - sep.at(1) - 1));
            int m = std::stoi(line.substr(sep.at(2) + 1, sep.at(3) - sep.at(2) - 1));
            std::wstring dest = UnescapeText(Utf8ToWide(line.substr(sep.at(3) + 1, sep.at(4) - sep.at(3) - 1)));
            std::wstring msg = UnescapeText(Utf8ToWide(line.substr(sep.at(4) + 1)));
            alarms.push_back({ h, m, msg, dest, en, tp, 30, {}, 0, L"" });
        }
    }
    LoadLibraryGroupsFromFile();
}
static void RefreshAlarmList() {
    if (!hListAlarms) return;
    SendMessageW(hListAlarms, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < alarms.size(); ++i) {
        std::wstring preview = alarms.at(i).message;
        std::replace(preview.begin(), preview.end(), L'\n', L' ');
        std::replace(preview.begin(), preview.end(), L'\r', L' ');

        wchar_t line[512] = {};
        if (alarms.at(i).type == 1) {
            swprintf(line, 512, L"#%d [%s] %02d:%02d (Cita, bus ~%d min -> %s) - %s",
                (int)(i + 1), alarms.at(i).enabled ? L"ON " : L"OFF",
                alarms.at(i).hour, alarms.at(i).minute,
                alarms.at(i).travelMinutes, alarms.at(i).destination.c_str(), preview.c_str());
        } else if (alarms.at(i).type == 2) {
            swprintf(line, 512, L"#%d [%s] %02d:%02d (Medicinas, %d grupos) - %s",
                (int)(i + 1), alarms.at(i).enabled ? L"ON " : L"OFF",
                alarms.at(i).hour, alarms.at(i).minute,
                (int)alarms.at(i).medGroups.size(), preview.c_str());
        } else {
            swprintf(line, 512, L"#%d [%s] %02d:%02d (Normal) - %s",
                (int)(i + 1), alarms.at(i).enabled ? L"ON " : L"OFF",
                alarms.at(i).hour, alarms.at(i).minute,
                preview.c_str());
        }
        SendMessageW(hListAlarms, LB_ADDSTRING, 0, (LPARAM)line);
    }
}

static std::wstring PickSingleImage(HWND owner, const wchar_t* title) {
    OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
    wchar_t fileBuf[MAX_PATH] = L"";
    ofn.hwndOwner = owner;
    ofn.lpstrTitle = title;
    ofn.lpstrFilter = L"Im\u00E1genes (JPG, PNG, BMP)\0*.jpg;*.jpeg;*.png;*.bmp\0Todos\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) return std::wstring(fileBuf);
    return L"";
}
static void RefreshCopySourceCombo() {
    if (!hMgrComboCopy) return;
    SendMessageW(hMgrComboCopy, CB_RESETCONTENT, 0, 0);
    copySourceIndices.clear();
    for (int i = 0; i < (int)alarms.size(); ++i) {
        if (!alarms.at(i).medGroups.empty()) {
            wchar_t buf[256] = {};
            swprintf(buf, 256, L"%02d:%02d - %s (%d grupos)",
                alarms.at(i).hour, alarms.at(i).minute,
                alarms.at(i).message.c_str(), (int)alarms.at(i).medGroups.size());
            SendMessageW(hMgrComboCopy, CB_ADDSTRING, 0, (LPARAM)buf);
            copySourceIndices.push_back(i);
        }
    }
    if (!copySourceIndices.empty()) {
        SendMessageW(hMgrComboCopy, CB_SETCURSEL, 0, 0);
    }
}
static void LoadAlarmIntoForm(int idx) {
    if (idx < 0 || idx >= (int)alarms.size()) return;
    editingIndex = idx;
    const auto& a = alarms.at(idx);

    wchar_t bH[8] = {}, bM[8] = {};
    swprintf(bH, 8, L"%02d", a.hour);
    swprintf(bM, 8, L"%02d", a.minute);
    SetWindowTextW(hMgrEditH, bH);
    SetWindowTextW(hMgrEditM, bM);
    SendMessageW(hMgrComboType, CB_SETCURSEL, a.type, 0);
    SetWindowTextW(hMgrComboDest, a.destination.c_str());
    SetWindowTextW(hMgrEditMsg, a.message.c_str());

    pendingGroups = a.medGroups;
    pendingSoundPath = a.soundPath;
    if (hMgrComboSnd) SendMessageW(hMgrComboSnd, CB_SETCURSEL, a.soundMode, 0);
    if (hMgrBtnSndFile) EnableWindow(hMgrBtnSndFile, a.soundMode == 2);
    wchar_t lbl[128] = {};
    swprintf(lbl, 128, L"Grupos (Caja + Pastilla): %d", (int)pendingGroups.size());
    SetWindowTextW(hMgrLblPhotos, lbl);

    wchar_t editStatus[128] = {};
    swprintf(editStatus, 128, L"EDITANDO #%d (%02d:%02d) - Modifica arriba y pulsa Guardar", idx + 1, a.hour, a.minute);
    SetWindowTextW(hMgrLblPhotos, editStatus);

    if (hMgrBtnAdd) SetWindowTextW(hMgrBtnAdd, L"Guardar Cambios");
    if (hMgrBtnCancelEdit) ShowWindow(hMgrBtnCancelEdit, SW_SHOW);
}
static LRESULT CALLBACK ManagerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        pendingGroups.clear();
            pendingSoundPath.clear();
        editingIndex = -1;
        CreateWindowW(L"STATIC", L"Direcci\u00F3n de Casa (origen para ruta en autob\u00FAs):", WS_VISIBLE | WS_CHILD,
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
            118, 92, 120, 120, hwnd, (HMENU)ID_MGR_TYPE, NULL, NULL);
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Normal");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Cita");
        SendMessageW(hMgrComboType, CB_ADDSTRING, 0, (LPARAM)L"Medicinas");
        SendMessageW(hMgrComboType, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"BUTTON", L"Grupos...", WS_VISIBLE | WS_CHILD,
            242, 90, 74, 30, hwnd, (HMENU)ID_MGR_PHOTOS, NULL, NULL);

        hMgrBtnAdd = CreateWindowW(L"BUTTON", L"A\u00F1adir Alarma", WS_VISIBLE | WS_CHILD,
            322, 90, 150, 30, hwnd, (HMENU)ID_MGR_ADD, NULL, NULL);

        hMgrLblPhotos = CreateWindowW(L"STATIC", L"Grupos (Caja + Pastilla): 0", WS_VISIBLE | WS_CHILD,
            15, 124, 340, 18, hwnd, NULL, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Limpiar", WS_VISIBLE | WS_CHILD,
            352, 122, 58, 22, hwnd, (HMENU)ID_MGR_CLRGRP, NULL, NULL);
        hMgrBtnCancelEdit = CreateWindowW(L"BUTTON", L"Cancelar", WS_CHILD,
            414, 122, 58, 22, hwnd, (HMENU)ID_MGR_CANCELED, NULL, NULL);

        CreateWindowW(L"STATIC", L"Copiar de:", WS_VISIBLE | WS_CHILD,
            15, 149, 72, 20, hwnd, NULL, NULL, NULL);
        hMgrComboCopy = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL,
            90, 146, 266, 150, hwnd, (HMENU)ID_MGR_COPYSRC, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Copiar grupos", WS_VISIBLE | WS_CHILD,
            362, 146, 110, 24, hwnd, (HMENU)ID_MGR_COPYBTN, NULL, NULL);
        RefreshCopySourceCombo();

        CreateWindowW(L"STATIC", L"Destino (solo para Cita):", WS_VISIBLE | WS_CHILD,
            15, 174, 440, 20, hwnd, NULL, NULL, NULL);


        LoadDestinations();
        hMgrComboDest = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL,
            15, 194, 457, 180, hwnd, (HMENU)ID_MGR_DEST, NULL, NULL);
        for (const auto& d : savedDestinations) {
            SendMessageW(hMgrComboDest, CB_ADDSTRING, 0, (LPARAM)d.c_str());
        }
        if (!savedDestinations.empty()) {
            SendMessageW(hMgrComboDest, CB_SETCURSEL, (WPARAM)(savedDestinations.size() - 1), 0);
        }
CreateWindowW(L"STATIC", L"Texto del aviso / Medicamento y dosis:", WS_VISIBLE | WS_CHILD,
            15, 254, 420, 20, hwnd, NULL, NULL, NULL);

                CreateWindowW(L"STATIC", L"Sonido alarma:", WS_VISIBLE | WS_CHILD,
            15, 226, 95, 20, hwnd, NULL, NULL, NULL);
        hMgrComboSnd = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST,
            115, 223, 210, 120, hwnd, (HMENU)ID_MGR_SNDMODE, NULL, NULL);
        SendMessageW(hMgrComboSnd, CB_ADDSTRING, 0, (LPARAM)L"Progresivo ascendente");
        SendMessageW(hMgrComboSnd, CB_ADDSTRING, 0, (LPARAM)L"Pitido cl\u00E1sico");
        SendMessageW(hMgrComboSnd, CB_ADDSTRING, 0, (LPARAM)L"MP3 / WAV");
        SendMessageW(hMgrComboSnd, CB_SETCURSEL, 0, 0);

        hMgrBtnSndFile = CreateWindowW(L"BUTTON", L"Elegir Audio...", WS_VISIBLE | WS_CHILD,
            332, 223, 140, 24, hwnd, (HMENU)ID_MGR_SNDFILE, NULL, NULL);
        EnableWindow(hMgrBtnSndFile, FALSE);
        hMgrEditMsg = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Es hora de aspirina",
            WS_VISIBLE | WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
            15, 274, 457, 48, hwnd, (HMENU)ID_MGR_MSG, NULL, NULL);

        hListAlarms = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_VISIBLE | WS_CHILD | LBS_NOTIFY | WS_VSCROLL,
            15, 330, 457, 115, hwnd, (HMENU)ID_MGR_LIST, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Activar/Des.", WS_VISIBLE | WS_CHILD,
            15, 452, 92, 30, hwnd, (HMENU)ID_MGR_TOGGLE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Editar", WS_VISIBLE | WS_CHILD,
            112, 452, 68, 30, hwnd, (HMENU)ID_MGR_EDIT, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Eliminar", WS_VISIBLE | WS_CHILD,
            185, 452, 76, 30, hwnd, (HMENU)ID_MGR_DEL, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Probar", WS_VISIBLE | WS_CHILD,
            266, 452, 62, 30, hwnd, (HMENU)ID_MGR_TESTSEL, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Ruta Bus", WS_VISIBLE | WS_CHILD,
            332, 452, 68, 30, hwnd, (HMENU)ID_MGR_ROUTE, NULL, NULL);

        CreateWindowW(L"BUTTON", L"G. Calendar", WS_VISIBLE | WS_CHILD,
            404, 452, 68, 30, hwnd, (HMENU)ID_MGR_GCAL, NULL, NULL);

        RefreshAlarmList();
            RefreshCopySourceCombo();
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == ID_MGR_LIST && code == LBN_DBLCLK) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            LoadAlarmIntoForm(sel);
            return 0;
        }
        if (id == ID_MGR_EDIT) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0) LoadAlarmIntoForm(sel);
            else MessageBoxW(hwnd, L"Selecciona primero una alarma de la lista para editarla.", L"Editar", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
                if (id == ID_MGR_SNDMODE && code == CBN_SELCHANGE) {
            int sm = (int)SendMessageW(hMgrComboSnd, CB_GETCURSEL, 0, 0);
            EnableWindow(hMgrBtnSndFile, sm == 2);
            return 0;
        }
        if (id == ID_MGR_SNDFILE) {
            OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
            wchar_t fName[MAX_PATH] = L"";
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Audio (MP3, WAV)\0*.mp3;*.wav\0Todos\0*.*\0";
            ofn.lpstrFile = fName;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                pendingSoundPath = fName;
            }
            return 0;
        }
        if (id == ID_MGR_TESTSEL) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                TriggerTestAlarm(sel);
            } else {
                MessageBoxW(hwnd, L"Selecciona primero una alarma de la lista para probarla.", L"Probar Alarma", MB_OK | MB_ICONINFORMATION);
            }
            return 0;
        }
        if (id == ID_MGR_CANCELED) {
            editingIndex = -1;
            pendingGroups.clear();
            pendingSoundPath.clear();
            SetWindowTextW(hMgrLblPhotos, L"Grupos (Caja + Pastilla): 0");
            if (hMgrBtnAdd) SetWindowTextW(hMgrBtnAdd, L"A\u00F1adir Alarma"); if (hMgrBtnCancelEdit) ShowWindow(hMgrBtnCancelEdit, SW_HIDE);
            if (hMgrBtnCancelEdit) ShowWindow(hMgrBtnCancelEdit, SW_HIDE);
            return 0;
        }
        if (id == ID_MGR_COPYBTN) {
            int cSel = (int)SendMessageW(hMgrComboCopy, CB_GETCURSEL, 0, 0);
            if (cSel >= 0 && cSel < (int)copySourceIndices.size()) {
                int srcAlarmIdx = copySourceIndices.at(cSel);
                const auto& srcGroups = alarms.at(srcAlarmIdx).medGroups;
                pendingGroups.insert(pendingGroups.end(), srcGroups.begin(), srcGroups.end());
                wchar_t lbl[128] = {};
                swprintf(lbl, 128, L"Grupos (Caja + Pastilla): %d", (int)pendingGroups.size());
                SetWindowTextW(hMgrLblPhotos, lbl);
            }
            return 0;
        }
        if (id == ID_MGR_PHOTOS) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (editingIndex == -1 && sel >= 0 && sel < (int)alarms.size() && alarms.at(sel).type == 2) {
                LoadAlarmIntoForm(sel);
            }
            OpenGroupEditorWindow(hwnd, &pendingGroups, hwnd);
        }
        else if (id == ID_MGR_CLRGRP) {
            pendingGroups.clear();
            pendingSoundPath.clear();
        editingIndex = -1;
            SetWindowTextW(hMgrLblPhotos, L"Grupos (Caja + Pastilla): 0");
        }
        else if (id == ID_MGR_SAVEHOME) {
            wchar_t bHome[256] = {};
            GetWindowTextW(hMgrEditHome, bHome, 256);
            std::wstring trimmed = TrimWString(bHome);
            if (trimmed.empty()) {
                MessageBoxW(hwnd, L"No puedes fijar una direcci\u00F3n de Casa en blanco.", L"Direcci\u00F3n vac\u00EDa", MB_OK | MB_ICONWARNING);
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
            std::wstring dest = (tp == 1) ? TrimWString(bDest) : L"";
            std::wstring msg = TrimWString(bMsg);

            if (tp == 1 && dest.empty()) {
                MessageBoxW(hwnd, L"Para una alarma de Cita debes elegir o escribir un Destino.", L"Falta destino", MB_OK | MB_ICONWARNING);
                break;
            }
            if (msg.empty()) {
                if (tp == 1) msg = dest;
                else if (tp == 2) msg = L"Tomar medicaci\u00F3n";
                else msg = L"Alarma";
            }

            if (tp == 1) {
                AddAndSaveDestination(dest);
                SendMessageW(hMgrComboDest, CB_RESETCONTENT, 0, 0);
                for (const auto& d : savedDestinations) {
                    SendMessageW(hMgrComboDest, CB_ADDSTRING, 0, (LPARAM)d.c_str());
                }
                SetWindowTextW(hMgrComboDest, dest.c_str());
            }
            int targetIdx = -1;
            if (editingIndex >= 0 && editingIndex < (int)alarms.size()) {
                int oldTravel = alarms.at(editingIndex).travelMinutes;
                bool oldEnabled = alarms.at(editingIndex).enabled;
                int sMode = hMgrComboSnd ? (int)SendMessageW(hMgrComboSnd, CB_GETCURSEL, 0, 0) : 0;
                alarms.at(editingIndex) = { h, m, msg, dest, oldEnabled, tp, (tp == 1 ? (oldTravel > 0 ? oldTravel : 30) : 0), pendingGroups, sMode, pendingSoundPath };
                targetIdx = editingIndex;
                editingIndex = -1;
            } else {
                int sMode = hMgrComboSnd ? (int)SendMessageW(hMgrComboSnd, CB_GETCURSEL, 0, 0) : 0;
                alarms.push_back({ h, m, msg, dest, true, tp, (tp == 1 ? 30 : 0), pendingGroups, sMode, pendingSoundPath });
                targetIdx = (int)alarms.size() - 1;
            }

            pendingGroups.clear();
            pendingSoundPath.clear();
            SetWindowTextW(hMgrLblPhotos, L"Grupos (Caja + Pastilla): 0");
            if (hMgrBtnAdd) SetWindowTextW(hMgrBtnAdd, L"A\u00F1adir Alarma");
            if (hMgrBtnCancelEdit) ShowWindow(hMgrBtnCancelEdit, SW_HIDE);

            SaveAlarmsToFile();
            RefreshAlarmList();
            RefreshCopySourceCombo();
            if (targetIdx >= 0) SendMessageW(hListAlarms, LB_SETCURSEL, targetIdx, 0);
            InvalidateRect(hMainWnd, NULL, FALSE);

            if (tp == 1 && targetIdx >= 0) {
                OpenGoogleMapsTransitRoute(dest, h, m, targetIdx);
            }
        }
        else if (id == ID_MGR_TOGGLE) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                alarms.at(sel).enabled = !alarms.at(sel).enabled;
                SaveAlarmsToFile();
                RefreshAlarmList();
            RefreshCopySourceCombo();
                SendMessageW(hListAlarms, LB_SETCURSEL, sel, 0);
                InvalidateRect(hMainWnd, NULL, FALSE);
            }
        }
        else if (id == ID_MGR_DEL) {
            int sel = (int)SendMessageW(hListAlarms, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)alarms.size()) {
                alarms.erase(alarms.begin() + sel);
                if (editingIndex == sel) { editingIndex = -1; if (hMgrBtnAdd) SetWindowTextW(hMgrBtnAdd, L"A\\u00F1adir Alarma"); }
                SaveAlarmsToFile();
                RefreshAlarmList();
            RefreshCopySourceCombo();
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
                std::wstring dest = (tp == 1) ? TrimWString(bDest) : L"";
                std::wstring msg = TrimWString(bMsg);
                if (msg.empty()) msg = (tp == 1) ? dest : L"Alarma";
                AlarmItem temp = { h, m, msg, dest, true, tp, (tp == 1 ? 30 : 0), pendingGroups };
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
                OpenGoogleMapsTransitRoute(bDest, h, m, -1);
            }
        }
        break;
    }

    case WM_USER + 2: {
        wchar_t lbl[128] = {};
        swprintf(lbl, 128, L"Grupos (Caja + Pastilla): %d", (int)pendingGroups.size());
        SetWindowTextW(hMgrLblPhotos, lbl);
        return 0;
    }

    case WM_USER + 1:
        RefreshAlarmList();
            RefreshCopySourceCombo();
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
    wcMgr.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wcMgr);
}

void OpenAlarmManagerWindow(HWND parent) {
    if (!hMgrWnd) {
        hMgrWnd = CreateWindowExW(0, L"AlarmManagerClass", L"Administraci\u00F3n de Alarmas",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            CW_USEDEFAULT, CW_USEDEFAULT, 560, 565, NULL, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hMgrWnd, SW_SHOW);
    } else {
        SetForegroundWindow(hMgrWnd);
    }
}