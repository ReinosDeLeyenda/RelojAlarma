#include "telegram_notify.h"
#include <winhttp.h>
#include <sstream>
#include <cstdio>
#include <vector>

#pragma comment(lib, "winhttp.lib")

// Log de depuracion de Telegram -> startup.log (solo si optDebugLogs)
extern bool optDebugLogs;
static void TgLog(const std::string& msg) {
    if (!optDebugLogs) return;
    wchar_t ep[MAX_PATH] = L""; GetModuleFileNameW(0, ep, MAX_PATH);
    std::wstring p(ep); size_t k = p.find_last_of(L"\\/");
    p = (k != std::wstring::npos) ? p.substr(0, k + 1) : L"";
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, (p + L"startup.log").c_str(), L"a, ccs=UTF-8") == 0 && fp) {
        SYSTEMTIME st; GetLocalTime(&st);
        int n = MultiByteToWideChar(CP_UTF8, 0, msg.c_str(), -1, 0, 0);
        std::vector<wchar_t> wb(n > 0 ? n : 1, 0);
        MultiByteToWideChar(CP_UTF8, 0, msg.c_str(), -1, wb.data(), n);
        fwprintf(fp, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [TG] %s\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, wb.data());
        fclose(fp);
    }
}
std::wstring optTelegramBotToken;
std::wstring optTelegramChatId;
bool optTelegramEnabled  = false;
bool optTelegramSendMaps = true;

static std::string W2U8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::vector<char> b(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b.data(), n, nullptr, nullptr);
    return std::string(b.data());
}
static std::wstring U82W(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::vector<wchar_t> b(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, b.data(), n);
    return std::wstring(b.data());
}
static std::string UrlEncodeBody(const std::string& s) {
    std::string out; char hex[8];
    for (unsigned char c : s) {
        if ((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
             c=='-'||c=='_'||c=='.'||c=='~') out += (char)c;
        else if (c==' ') out += '+';
        else { sprintf_s(hex, "%%%02X", c); out += hex; }
    }
    return out;
}
static bool HttpPostForm(const std::wstring& host, const std::wstring& path,
                         const std::string& body, std::string& outResp)
{
    outResp.clear();
    HINTERNET hS = WinHttpOpen(L"RelojAlarma/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hS) return false;
    WinHttpSetTimeouts(hS, 5000, 5000, 8000, 8000);
    HINTERNET hC = WinHttpConnect(hS, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    bool ok = false;
    if (hC) {
        HINTERNET hR = WinHttpOpenRequest(hC, L"POST", path.c_str(), nullptr,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE);
        if (hR) {
            std::wstring hdr = L"Content-Type: application/x-www-form-urlencoded\r\n";
            // Log URL (token enmascarado)
            {
                std::wstring masked = path;
                size_t bt = masked.find(L"/bot");
                if (bt != std::wstring::npos) {
                    size_t sl = masked.find(L"/", bt + 4);
                    if (sl != std::wstring::npos && sl > bt + 4) {
                        std::wstring tokenPart = masked.substr(bt + 4, sl - (bt + 4));
                        if (tokenPart.size() > 8) {
                            std::wstring shortToken = tokenPart.substr(0, 6) + L"..." + tokenPart.substr(tokenPart.size() - 4);
                            masked = masked.substr(0, bt + 4) + shortToken + masked.substr(sl);
                        }
                    }
                }
                TgLog("POST https://api.telegram.org" + W2U8(masked));
                TgLog("Body: " + body);
            }
            BOOL sendOk = WinHttpSendRequest(hR, hdr.c_str(), (DWORD)-1,
                                   (LPVOID)body.data(), (DWORD)body.size(),
                                   (DWORD)body.size(), 0);
            if (!sendOk) {
                TgLog("FALLO WinHttpSendRequest. GetLastError=" + std::to_string(GetLastError()));
            } else {
                BOOL recvOk = WinHttpReceiveResponse(hR, nullptr);
                if (!recvOk) {
                    TgLog("FALLO WinHttpReceiveResponse. GetLastError=" + std::to_string(GetLastError()));
                } else {
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(hR, &avail) && avail > 0) {
                        std::vector<char> buf(avail + 1, 0); DWORD rd = 0;
                        if (WinHttpReadData(hR, buf.data(), avail, &rd) && rd > 0)
                            outResp.append(buf.data(), rd);
                    }
                    DWORD status = 0, sz = sizeof(status);
                    WinHttpQueryHeaders(hR, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
                    TgLog("HTTP " + std::to_string(status) + " resp: " + outResp);
                    ok = true;
                }
            }
            WinHttpCloseHandle(hR);
        }
        WinHttpCloseHandle(hC);
    }
    WinHttpCloseHandle(hS);
    return ok;
}
static bool TelegramResponseOk(const std::string& r) {
    size_t p = r.find("\"ok\"");
    if (p == std::string::npos) return false;
    p = r.find(':', p); if (p == std::string::npos) return false;
    return r.find("true", p) != std::string::npos;
}
static bool SendRaw(const std::string& methodPath, const std::string& body) {
    if (!optTelegramEnabled) { TgLog("SKIP: Telegram deshabilitado"); return false; }
    if (optTelegramBotToken.empty()) { TgLog("SKIP: token vacio"); return false; }
    if (optTelegramChatId.empty()) { TgLog("SKIP: chatId vacio"); return false; }
    std::string resp;
    bool net = HttpPostForm(L"api.telegram.org",
                            L"/bot" + optTelegramBotToken + U82W(methodPath),
                            body, resp);
    if (!net) { TgLog("FALLO: HttpPostForm devolvio false (red/TLS/host)"); return false; }
    bool parsed = TelegramResponseOk(resp);
    if (!parsed) {
        TgLog("FALLO: TelegramResponseOk=false. Respuesta cruda: " + resp);
    } else {
        TgLog("OK: mensaje enviado correctamente");
    }
    return parsed;
}
bool TelegramSendMessage(const std::wstring& text, bool silent) {
    if (!optTelegramEnabled || optTelegramBotToken.empty() || optTelegramChatId.empty()) return false;
    std::ostringstream body;
    body << "chat_id=" << UrlEncodeBody(W2U8(optTelegramChatId));
    body << "&text="    << UrlEncodeBody(W2U8(text));
    body << "&parse_mode=HTML";
    body << "&disable_notification=" << (silent ? "true" : "false");
    return SendRaw("/sendMessage", body.str());
}
bool TelegramSendMessageWithButtons(const std::wstring& text,
        const std::vector<std::pair<std::wstring,std::wstring>>& buttons)
{
    if (!optTelegramEnabled || optTelegramBotToken.empty() || optTelegramChatId.empty()) return false;
    std::string rm = "{\"inline_keyboard\":[[";
    for (size_t i = 0; i < buttons.size(); ++i) {
        if (i) rm += ",";
        std::string t = W2U8(buttons[i].first);
        for (char& c : t) if (c == '"') c = '\'';
        std::string u = W2U8(buttons[i].second);
        for (char& c : u) if (c == '"') c = '%';
        rm += "{\"text\":\"" + t + "\",\"url\":\"" + u + "\"}";
    }
    rm += "]]}";
    std::ostringstream body;
    body << "chat_id=" << UrlEncodeBody(W2U8(optTelegramChatId));
    body << "&text="    << UrlEncodeBody(W2U8(text));
    body << "&parse_mode=HTML";
    body << "&reply_markup=" << UrlEncodeBody(rm);
    return SendRaw("/sendMessage", body.str());
}
bool TelegramTestConnection() {
    if (optTelegramBotToken.empty()) return false;
    std::ostringstream body;
    body << "chat_id=" << UrlEncodeBody(W2U8(optTelegramChatId));
    body << "&text="    << UrlEncodeBody(W2U8(L"\u2705 <b>Reloj Alarma</b>: conexión Telegram OK."));
    body << "&parse_mode=HTML";
    return SendRaw("/sendMessage", body.str());
}
void TelegramNotifyAlarm(const std::wstring& alarmLabel,
                         const std::wstring& extraText,
                         const std::wstring& mapUrl)
{
    if (!optTelegramEnabled) return;
    std::wstring msg = L"\xF0\x9F\x94\x94 <b>" + alarmLabel + L"</b>\n";
    if (!extraText.empty()) msg += L"<i>" + extraText + L"</i>\n";
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t buf[64];
    swprintf_s(buf, L"\u23F0 %04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    msg += buf;
    if (optTelegramSendMaps && !mapUrl.empty()) {
        std::vector<std::pair<std::wstring,std::wstring>> btns;
        btns.emplace_back(L"\xF0\x9F\x97\xBA Ver en el mapa", mapUrl);
        TelegramSendMessageWithButtons(msg, btns);
    } else {
        TelegramSendMessage(msg);
    }
}