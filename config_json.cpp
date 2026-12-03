#include "updater.h"
#include "tv_cast.h"
#include "config_json.h"
#include "alarm_manager.h"
#include "options_window.h"
#include "audio_ui.h"
#include "pharmacy_finder.h"
#include "telegram_notify.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <cstdio>

extern std::vector<std::wstring> savedDestinations;

static std::string WideToUtf8J(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::vector<char> buf(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, buf.data(), size, NULL, NULL);
    return std::string(buf.data());
}

static std::wstring Utf8ToWideJ(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    std::vector<wchar_t> buf(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, buf.data(), size);
    return std::wstring(buf.data());
}

std::wstring GetDefaultJsonPath() {
    wchar_t exePath[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring p(exePath);
    size_t pos = p.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? (p.substr(0, pos + 1) + L"configuracion.json") : L"configuracion.json";
}

static std::string JsonEscape(const std::wstring& ws) {
    std::string s = WideToUtf8J(ws);
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else if (c == '\t') out += "\\t";
        else out += (char)c;
    }
    out += "\"";
    return out;
}

static std::wstring EnsureRelativePhoto(const std::wstring& srcPath) {
    if (srcPath.empty()) return L"";
    if (srcPath.find(L':') == std::wstring::npos && srcPath.find(L"\\\\") != 0) return srcPath;

    std::wstring exeDir = GetDefaultJsonPath();
    size_t sp = exeDir.find_last_of(L"\\/");
    exeDir = (sp != std::wstring::npos) ? exeDir.substr(0, sp + 1) : L"";
    std::wstring imgFolder = exeDir + L"imagenes";
    CreateDirectoryW(imgFolder.c_str(), NULL);

    size_t np = srcPath.find_last_of(L"\\/");
    std::wstring fname = (np != std::wstring::npos) ? srcPath.substr(np + 1) : srcPath;
    std::wstring destFull = imgFolder + L"\\" + fname;

    if (GetFileAttributesW(srcPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(srcPath.c_str(), destFull.c_str(), FALSE);
    }
    return L"imagenes\\" + fname;
}
void SaveAllToJsonFile(const std::wstring& customPath) {
    std::wstring target = customPath.empty() ? GetDefaultJsonPath() : customPath;
    std::ofstream f(target, std::ios::binary);
    if (!f.is_open()) return;

    f << "{\n";
    f << "  \"homeAddress\": " << JsonEscape(homeAddress) << ",\n";
    f << "  \"options\": {\n";
    f << "    \"startMinimized\": " << (optStartMinimized ? "true" : "false") << ",\n";
    f << "    \"debugLogs\": " << optDebugLevel << ",\n";
    f << "    \"httpPort\": " << optHttpPort << ",\n";
    f << "    \"alarmDurationMins\": " << optAlarmDurationMins << ",\n";
    f << "    \"turnOffTvAfterAlarm\": " << (optTurnOffTvAfterAlarm ? "true" : "false") << ",\n";
    f << "    \"minimizeToTray\": " << (optMinimizeToTray ? "true" : "false") << ",\n";
    f << "    \"fontName\": " << JsonEscape(currentFontName) << ",\n";
    f << "    \"telegramEnabled\": "  << (optTelegramEnabled  ? "true" : "false") << ",\n";
    f << "    \"telegramSendMaps\": " << (optTelegramSendMaps ? "true" : "false") << ",\n";
    f << "    \"telegramBotToken\": " << JsonEscape(optTelegramBotToken) << ",\n";
    f << "    \"telegramChatId\": "   << JsonEscape(optTelegramChatId)   << ",\n";
    f << "    \"tvEnabled\": " << (optTvEnabled ? "true" : "false") << ",\n"; f << "    \"tvCastMaps\": " << (optTvCastMaps ? "true" : "false") << ",\n"; f << "    \"serverMode\": " << (optServerMode ? "true" : "false") << ",\n"; f << "    \"tvMethod\": " << optTvMethod << ",\n";
    f << "    \"tvName\": " << JsonEscape(optTvName) << ",\n"; f << "    \"tvPin\": " << JsonEscape(optTvPin) << ",\n"; f << "    \"tvPin\": " << JsonEscape(optTvPin) << ",\n";
    if (cofList.empty()) LoadCofList();
    f << "    \"colegiosFarmacia\": [\n";
    for (size_t ci = 0; ci < cofList.size(); ++ci) {
      f << "      { \"keywords\": " << JsonEscape(cofList.at(ci).keywords) << ", \"name\": " << JsonEscape(cofList.at(ci).name) << ", \"url\": " << JsonEscape(cofList.at(ci).url) << " }" << (ci + 1 < cofList.size() ? "," : "") << "\n";
    }
    f << "    ],\n";
    f << "    \"tvMacs\": [";
    for (size_t m = 0; m < optTvMacs.size(); ++m) {
        if (m > 0) f << ", ";
        f << JsonEscape(optTvMacs.at(m));
    }
    f << "]\n";
    f << "  },\n";
    f << "  \"pharmacies\": {\n";
    f << "    \"favorite\": " << JsonEscape(favPharmacy) << ",\n";
    f << "    \"guardFavorite\": " << JsonEscape(favGuardPharmacy) << "\n";
    f << "  },\n";

    f << "  \"destinations\": [";
    for (size_t i = 0; i < savedDestinations.size(); ++i) {
        if (i > 0) f << ", ";
        f << JsonEscape(savedDestinations.at(i));
    }
    f << "],\n";

    f << "  \"libraryGroups\": [\n";
    for (size_t i = 0; i < libraryGroups.size(); ++i) {
        f << "    { \"name\": " << JsonEscape(libraryGroups.at(i).name) << ", \"deleted\": " << (libraryGroups.at(i).deleted ? "true" : "false") << ", \"photos\": [";
        for (size_t p = 0; p < libraryGroups.at(i).photos.size(); ++p) {
            if (p > 0) f << ", ";
            f << JsonEscape(EnsureRelativePhoto(libraryGroups.at(i).photos.at(p)));
        }
        f << "] }" << (i + 1 < libraryGroups.size() ? "," : "") << "\n";
    }
    f << "  ],\n";

    f << "  \"alarms\": [\n";
    for (size_t i = 0; i < alarms.size(); ++i) {
        const auto& a = alarms.at(i);
        f << "    {\n";
        f << "      \"enabled\": " << (a.enabled ? "true" : "false") << ",\n";
        f << "      \"deleted\": " << (a.deleted ? "true" : "false") << ",\n";
        f << "      \"type\": " << a.type << ",\n";
        f << "      \"hour\": " << a.hour << ",\n";
        f << "      \"minute\": " << a.minute << ",\n";
        f << "      \"year\": " << a.year << ",\n";
        f << "      \"month\": " << a.month << ",\n";
        f << "      \"day\": " << a.day << ",\n";
        f << "      \"destination\": " << JsonEscape(a.destination) << ",\n";
        f << "      \"message\": " << JsonEscape(a.message) << ",\n";
        f << "      \"travelMinutes\": " << a.travelMinutes << ",\n";
        f << "      \"soundMode\": " << a.soundMode << ",\n";
        f << "      \"soundPath\": " << JsonEscape(a.soundPath) << ",\n";
        f << "      \"medGroups\": [\n";
        for (size_t g = 0; g < a.medGroups.size(); ++g) {
            f << "        { \"name\": " << JsonEscape(a.medGroups.at(g).name) << ", \"photos\": [";
            for (size_t p = 0; p < a.medGroups.at(g).photos.size(); ++p) {
                if (p > 0) f << ", ";
                f << JsonEscape(EnsureRelativePhoto(a.medGroups.at(g).photos.at(p)));
            }
            f << "] }" << (g + 1 < a.medGroups.size() ? "," : "") << "\n";
        }
        f << "      ]\n";
        f << "    }" << (i + 1 < alarms.size() ? "," : "") << "\n";
    }
    f << "  ]\n";
    f << "}\n";
}
static void SkipWs(const std::string& s, size_t& i) {
    while (i < s.size() && (s[ i ] == ' ' || s[ i ] == '\t' || s[ i ] == '\r' || s[ i ] == '\n')) i++;
}

static std::wstring ParseJsonString(const std::string& s, size_t& i) {
    SkipWs(s, i);
    if (i >= s.size()) return L""; if (s[ i ] != '"') { i++; return L""; }
    i++;
    std::string raw;
    while (i < s.size()) {
        char c = s[ i++ ];
        if (c == '"') break;
        if (c == '\\' && i < s.size()) {
            char n = s[ i++ ];
            if (n == '"') raw += '"';
            else if (n == '\\') raw += '\\';
            else if (n == 'n') raw += '\n';
            else if (n == 'r') raw += '\r';
            else if (n == 't') raw += '\t';
            else raw += n;
        } else {
            raw += c;
        }
    }
    return Utf8ToWideJ(raw);
}

static int ParseJsonInt(const std::string& s, size_t& i, int defVal = 0) {
    SkipWs(s, i);
    size_t start = i;
    if (i < s.size() && (s[ i ] == '-' || s[ i ] == '+')) i++;
    while (i < s.size() && s[ i ] >= '0' && s[ i ] <= '9') i++;
    if (i == start) return defVal;
    try { return std::stoi(s.substr(start, i - start)); } catch (...) { return defVal; }
}

static bool ParseJsonBool(const std::string& s, size_t& i, bool defVal = false) {
    SkipWs(s, i);
    if (s.compare(i, 4, "true") == 0) { i += 4; return true; }
    if (s.compare(i, 5, "false") == 0) { i += 5; return false; }
    return defVal;
}

static std::vector<std::wstring> ParseStringArray(const std::string& s, size_t& i) {
    std::vector<std::wstring> arr;
    SkipWs(s, i);
    if (i >= s.size() || s[ i ] != '[') return arr;
    i++;
    while (i < s.size()) {
        SkipWs(s, i);
        if (s[ i ] == ']') { i++; break; }
        if (s[ i ] == ',') { i++; continue; }
        arr.push_back(ParseJsonString(s, i));
    }
    return arr;
}

static MedGroup ParseMedGroupObj(const std::string& s, size_t& i) {
    MedGroup mg;
    SkipWs(s, i);
    if (i >= s.size() || s[ i ] != '{') return mg;
    i++;
    while (i < s.size()) {
        SkipWs(s, i);
        if (s[ i ] == '}') { i++; break; }
        if (s[ i ] == ',') { i++; continue; }
        std::wstring key = ParseJsonString(s, i);
        SkipWs(s, i);
        if (i < s.size() && s[ i ] == ':') i++;
        if (key == L"name") mg.name = ParseJsonString(s, i);
        else if (key == L"deleted") mg.deleted = ParseJsonBool(s, i, false);
        else if (key == L"photos") mg.photos = ParseStringArray(s, i);
    }
    return mg;
}

static std::vector<MedGroup> ParseMedGroupArray(const std::string& s, size_t& i) {
    std::vector<MedGroup> list;
    SkipWs(s, i);
    if (i >= s.size() || s[ i ] != '[') return list;
    i++;
    while (i < s.size()) {
        SkipWs(s, i);
        if (s[ i ] == ']') { i++; break; }
        if (s[ i ] == ',') { i++; continue; }
        list.push_back(ParseMedGroupObj(s, i));
    }
    return list;
}

static AlarmItem ParseAlarmObj(const std::string& s, size_t& i) {
    AlarmItem al = { 9, 0, L"", L"", true, 0, 0, {}, 0, L"" };
    SkipWs(s, i);
    if (i >= s.size() || s[ i ] != '{') return al;
    i++;
    while (i < s.size()) {
        SkipWs(s, i);
        if (s[ i ] == '}') { i++; break; }
        if (s[ i ] == ',') { i++; continue; }
        std::wstring key = ParseJsonString(s, i);
        SkipWs(s, i);
        if (i < s.size() && s[ i ] == ':') i++;
        if (key == L"enabled") al.enabled = ParseJsonBool(s, i, true);
        else if (key == L"deleted") al.deleted = ParseJsonBool(s, i, false);
        else if (key == L"type") al.type = ParseJsonInt(s, i, 0);
        else if (key == L"hour") al.hour = ParseJsonInt(s, i, 9);
        else if (key == L"minute") al.minute = ParseJsonInt(s, i, 0);
        else if (key == L"year") al.year = ParseJsonInt(s, i, 0);
        else if (key == L"month") al.month = ParseJsonInt(s, i, 0);
        else if (key == L"day") al.day = ParseJsonInt(s, i, 0);
        else if (key == L"destination") al.destination = ParseJsonString(s, i);
        else if (key == L"message") al.message = ParseJsonString(s, i);
        else if (key == L"travelMinutes") al.travelMinutes = ParseJsonInt(s, i, 0);
        else if (key == L"soundMode") al.soundMode = ParseJsonInt(s, i, 0);
        else if (key == L"soundPath") al.soundPath = ParseJsonString(s, i);
        else if (key == L"medGroups") al.medGroups = ParseMedGroupArray(s, i);
    }
    return al;
}

bool LoadAllFromJsonFile(const std::wstring& customPath) {
    std::wstring target = customPath.empty() ? GetDefaultJsonPath() : customPath;
    std::ifstream f(target, std::ios::binary);
    if (!f.is_open()) return false;

    std::stringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    size_t i = 0;
    SkipWs(s, i);
    if (i >= s.size() || s[ i ] != '{') return false;
    i++;

    while (i < s.size()) {
        SkipWs(s, i);
        if (s[ i ] == '}') { i++; break; }
        if (s[ i ] == ',') { i++; continue; }
        std::wstring key = ParseJsonString(s, i);
        SkipWs(s, i);
        if (i < s.size() && s[ i ] == ':') i++;

        if (key == L"homeAddress") {
            homeAddress = ParseJsonString(s, i);
        } else if (key == L"options") {
            SkipWs(s, i);
            if (i < s.size() && s[ i ] == '{') {
                i++;
                while (i < s.size()) {
                    SkipWs(s, i);
                    if (s[ i ] == '}') { i++; break; }
                    if (s[ i ] == ',') { i++; continue; }
                    std::wstring ok = ParseJsonString(s, i);
                    SkipWs(s, i);
                    if (i < s.size() && s[ i ] == ':') i++;
                    if (ok == L"startMinimized") optStartMinimized = ParseJsonBool(s, i, false);
      if (s.compare(i, 12, "\"debugLogs\": ") == 0) {
                    i += 12;
                    int val = ParseJsonInt(s, i, 0);
                    optDebugLevel = val;
                    optDebugLogs = (val >= 1);
                    optMuteSounds = (val >= 2);
                    }
                    else if (ok == L"minimizeToTray") optMinimizeToTray = ParseJsonBool(s, i, true);
                    else if (ok == L"fontName") currentFontName = ParseJsonString(s, i);
                    else if (ok == L"telegramEnabled")  optTelegramEnabled  = ParseJsonBool(s, i, false);
                    else if (ok == L"telegramSendMaps") optTelegramSendMaps = ParseJsonBool(s, i, true);
                    else if (ok == L"telegramBotToken") optTelegramBotToken = ParseJsonString(s, i);
                    else if (ok == L"telegramChatId")   optTelegramChatId   = ParseJsonString(s, i);
                    else if (ok == L"tvEnabled") optTvEnabled = ParseJsonBool(s, i, false); else if (ok == L"tvCastMaps") optTvCastMaps = ParseJsonBool(s, i, true); else if (ok == L"serverMode") optServerMode = ParseJsonBool(s, i, false);
                    else if (ok == L"tvName") optTvName = ParseJsonString(s, i); else if (ok == L"tvPin") optTvPin = ParseJsonString(s, i); else if (ok == L"tvMethod") optTvMethod = ParseJsonInt(s, i, 0);
      if (ok == L"githubRepo") optGithubRepo = ParseJsonString(s, i);
      if (ok == L"httpPort") optHttpPort = ParseJsonInt(s, i, 18923);
                    else if (ok == L"colegiosFarmacia") {
                      cofList.clear(); SkipWs(s, i);
                      if (i < s.size() && s.at(i) == L'[') {
                        ++i;
                        while (i < s.size()) {
                          SkipWs(s, i);
                          if (i < s.size() && s.at(i) == L']') { ++i; break; }
                          if (i < s.size() && s.at(i) == L'{') {
                            ++i; CofEntry ce;
                            while (i < s.size()) {
                              SkipWs(s, i);
                              if (i < s.size() && s.at(i) == L'}') { ++i; break; }
                              std::wstring ck = ParseJsonString(s, i);
                              SkipWs(s, i); if (i < s.size() && s.at(i) == L':') ++i;
                              if (ck == L"keywords") ce.keywords = ParseJsonString(s, i);
                              else if (ck == L"name") ce.name = ParseJsonString(s, i);
                              else if (ck == L"url") ce.url = ParseJsonString(s, i);
                              else ParseJsonString(s, i);
                              SkipWs(s, i); if (i < s.size() && s.at(i) == L',') ++i;
                            }
                            if (!ce.url.empty()) cofList.push_back(ce);
                          } else ++i;
                          SkipWs(s, i); if (i < s.size() && s.at(i) == L',') ++i;
                        }
                      }
                    }
                    else if (ok == L"tvMacs") optTvMacs = ParseStringArray(s, i);
                    else if (ok == L"tvMac") { std::wstring single = ParseJsonString(s, i); if (!single.empty()) optTvMacs.push_back(single); }
                }
            }
        } else if (key == L"pharmacies") {
            SkipWs(s, i);
            if (i < s.size() && s[ i ] == '{') {
                i++;
                while (i < s.size()) {
                    SkipWs(s, i);
                    if (s[ i ] == '}') { i++; break; }
                    if (s[ i ] == ',') { i++; continue; }
                    std::wstring pk = ParseJsonString(s, i);
                    SkipWs(s, i);
                    if (i < s.size() && s[ i ] == ':') i++;
                    if (pk == L"favorite") favPharmacy = ParseJsonString(s, i);
                    else if (pk == L"guardFavorite") favGuardPharmacy = ParseJsonString(s, i);
                }
            }
        } else if (key == L"destinations") {
            savedDestinations = ParseStringArray(s, i);
        } else if (key == L"libraryGroups") {
            libraryGroups = ParseMedGroupArray(s, i);
        } else if (key == L"alarms") {
            alarms.clear();
            SkipWs(s, i);
            if (i < s.size() && s[ i ] == '[') {
                i++;
                while (i < s.size()) {
                    SkipWs(s, i);
                    if (s[ i ] == ']') { i++; break; }
                    if (s[ i ] == ',') { i++; continue; }
                    alarms.push_back(ParseAlarmObj(s, i));
                }
            }
        }
    }
    return true;
}
