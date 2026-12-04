
#include "telegram_notify.h"
#include "strutil.h"
#include "applog.h"
#include "paths.h"
#include <winhttp.h>
#include <sstream>
#include <cstdio>
#include <vector>

#pragma comment(lib, "winhttp.lib")

// Wrapper local: UrlEncodeBody(s) = UrlEncode(Utf8ToWide(s), true) convertido a UTF-8
// (equivalente a application/x-www-form-urlencoded)
static std::string UrlEncodeBody(const std::string& s) {
    return WideToUtf8(UrlEncode(Utf8ToWide(s), true));
}

extern bool optDebugLogs;
std::wstring optTelegramBotToken;
std::wstring optTelegramChatId;
static std::wstring g_tgLastError = L"";   // ultimo error legible de Telegram
bool optTelegramEnabled  = false;
bool optTelegramSendMaps = true;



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
                AppLog(L"TG", "POST https://api.telegram.org" + WideToUtf8(masked));
                AppLog(L"TG", "Body: " + body);
            }
            BOOL sendOk = WinHttpSendRequest(hR, hdr.c_str(), (DWORD)-1,
                                   (LPVOID)body.data(), (DWORD)body.size(),
                                   (DWORD)body.size(), 0);
            if (!sendOk) {
                AppLog(L"TG", "FALLO WinHttpSendRequest. GetLastError=" + std::to_string(GetLastError()));
            } else {
                BOOL recvOk = WinHttpReceiveResponse(hR, nullptr);
                if (!recvOk) {
                    AppLog(L"TG", "FALLO WinHttpReceiveResponse. GetLastError=" + std::to_string(GetLastError()));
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
                    AppLog(L"TG", "HTTP " + std::to_string(status) + " resp: " + outResp);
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
// Extrae error_code y description del JSON de Telegram y lo traduce a espanol
static void TgParseError(const std::string& resp) {
    g_tgLastError.clear();
    // error_code
    int errCode = 0;
    size_t ep = resp.find("\"error_code\"");
    if (ep != std::string::npos) {
        size_t colon = resp.find(':', ep);
        if (colon != std::string::npos) {
            size_t numStart = resp.find_first_of("-0123456789", colon + 1);
            if (numStart != std::string::npos) {
                size_t numEnd = resp.find_first_not_of("0123456789", numStart);
                std::string numStr = resp.substr(numStart, numEnd == std::string::npos ? std::string::npos : numEnd - numStart);
                try { errCode = std::stoi(numStr); } catch (...) { errCode = 0; }
            }
        }
    }
    // description
    std::string desc;
    size_t dp = resp.find("\"description\"");
    if (dp != std::string::npos) {
        size_t q1 = resp.find('"', resp.find(':', dp) + 1);
        if (q1 != std::string::npos) {
            size_t q2 = resp.find('"', q1 + 1);
            if (q2 != std::string::npos && q2 > q1) desc = resp.substr(q1 + 1, q2 - q1 - 1);
        }
    }
    // Traducir a algo util para el usuario
    std::wstring descW = Utf8ToWide(desc);
    if (errCode == 401 || desc.find("Unauthorized") != std::string::npos) {
        g_tgLastError = L"El TOKEN del bot es incorrecto o ha sido revocado.\n\nRevisa el Bot Token de @BotFather en Opciones > Telegram.";
    } else if (errCode == 404 || desc.find("Not Found") != std::string::npos) {
        g_tgLastError = L"El TOKEN del bot no existe (404).\n\nComprueba que no falte ning\u00FAn car\u00E1cter ni sobre ninguno.";
    } else if (desc.find("chat not found") != std::string::npos) {
        g_tgLastError = L"El CHAT ID no existe o el bot no est\u00E1 en ese chat.\n\n"
                        L"1. A\u00F1ade el bot al grupo/canal (como miembro con permiso para escribir).\n"
                        L"2. Env\u00EDa un mensaje en el grupo.\n"
                        L"3. Abre https://api.telegram.org/bot<TU_TOKEN>/getUpdates y copia el \"chat\":{\"id\":-100...}\n"
                        L"4. Si getUpdates sale vac\u00EDo, desactiva el webhook con /deleteWebhook.";
    } else if (desc.find("can't parse entities") != std::string::npos) {
        g_tgLastError = L"El TEXTO tiene HTML inv\u00E1lido (parse_mode=HTML).\n\nRevisa que no haya <, > o & sin escapar en el mensaje.";
    } else if (desc.find("bot was blocked") != std::string::npos) {
        g_tgLastError = L"El usuario BLOQUE\u00D3 al bot.\n\nDesbloqu\u00E9alo desde Telegram.";
    } else if (desc.find("bot is not a member") != std::string::npos || desc.find("not enough rights") != std::string::npos) {
        g_tgLastError = L"El bot no es miembro del grupo/canal o no tiene permiso para enviar mensajes.\n\nA\u00F1\u00E1delo como administrador o miembro con permiso de escritura.";
    } else if (errCode == 409 || desc.find("terminated by other") != std::string::npos) {
        g_tgLastError = L"Hay un WEBHOOK activo o dos instancias del bot.\n\nVisita https://api.telegram.org/bot<TU_TOKEN>/deleteWebhook";
    } else if (errCode == 400) {
        g_tgLastError = L"Petici\u00F3n incorrecta (400).\n\nTelegram dice: " + descW;
    } else if (errCode > 0) {
        g_tgLastError = L"Error " + std::to_wstring(errCode) + L" de Telegram.\n\n" + descW;
    } else {
        g_tgLastError = L"Error desconocido. Respuesta de Telegram:\n" + descW;
    }
    if (g_tgLastError.empty()) g_tgLastError = L"Error desconocido.";
}

std::wstring TelegramGetLastError() { return g_tgLastError; }

static bool SendRaw(const std::string& methodPath, const std::string& body) {
    if (!optTelegramEnabled) { AppLog(L"TG", "SKIP: Telegram deshabilitado"); return false; }
    if (optTelegramBotToken.empty()) { AppLog(L"TG", "SKIP: token vacio"); return false; }
    if (optTelegramChatId.empty()) { AppLog(L"TG", "SKIP: chatId vacio"); return false; }
    std::string resp;
    bool net = HttpPostForm(L"api.telegram.org",
                            L"/bot" + optTelegramBotToken + Utf8ToWide(methodPath),
                            body, resp);
    if (!net) {
        g_tgLastError = L"No se pudo conectar con api.telegram.org.\n\nComprueba tu conexi\u00F3n a Internet, firewall o antivirus.";
        AppLog(L"TG", "FALLO: HttpPostForm devolvio false (red/TLS/host)");
        return false;
    }
    bool parsed = TelegramResponseOk(resp);
    if (!parsed) {
        AppLog(L"TG", "FALLO: TelegramResponseOk=false. Respuesta cruda: " + resp);
        TgParseError(resp);
    } else {
        g_tgLastError.clear();
        AppLog(L"TG", "OK: mensaje enviado correctamente");
    }
    return parsed;
}
bool TelegramSendMessage(const std::wstring& text, bool silent) {
    if (!optTelegramEnabled || optTelegramBotToken.empty() || optTelegramChatId.empty()) return false;
    std::ostringstream body;
    body << "chat_id=" << WideToUtf8(UrlEncode(optTelegramChatId));
    body << "&text="    << WideToUtf8(UrlEncode(text));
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
        std::string t = WideToUtf8(buttons[i].first);
        for (char& c : t) if (c == '"') c = '\'';
        std::string u = WideToUtf8(buttons[i].second);
        for (char& c : u) if (c == '"') c = '%';
        rm += "{\"text\":\"" + t + "\",\"url\":\"" + u + "\"}";
    }
    rm += "]]}";
    std::ostringstream body;
    body << "chat_id=" << WideToUtf8(UrlEncode(optTelegramChatId));
    body << "&text="    << WideToUtf8(UrlEncode(text));
    body << "&parse_mode=HTML";
    body << "&reply_markup=" << UrlEncodeBody(rm);
    return SendRaw("/sendMessage", body.str());
}
bool TelegramTestConnection() {
    g_tgLastError.clear();
    if (optTelegramBotToken.empty()) {
        g_tgLastError = L"El Bot Token est\u00E1 vac\u00EDo.\n\nCons\u00EDguelo en @BotFather (/newbot) y p\u00E9galo en Opciones > Telegram.";
        return false;
    }
    if (optTelegramChatId.empty()) {
        g_tgLastError = L"El Chat ID est\u00E1 vac\u00EDo.\n\nUsa https://api.telegram.org/bot<TU_TOKEN>/getUpdates para obtenerlo.";
        return false;
    }
    std::string tokenU8 = WideToUtf8(optTelegramBotToken);
    if (tokenU8.find(':') == std::string::npos) {
        g_tgLastError = L"El Bot Token no tiene el formato correcto.\n\nDebe ser algo como 123456789:AAH... (n\u00FAmeros, dos puntos, letras).";
        return false;
    }
    std::ostringstream body;
    body << "chat_id=" << WideToUtf8(UrlEncode(optTelegramChatId));
    body << "&text="    << WideToUtf8(UrlEncode(L"\u2705 <b>Reloj Alarma</b>: conexión Telegram OK."));
    body << "&parse_mode=HTML";
    return SendRaw("/sendMessage", body.str());
}
// ==================== Envio de fotos (multipart/form-data) ====================
static std::wstring ResolvePhotoPath(const std::wstring& p) {
    return ResolveRelativePath(p);
}

bool TelegramSendPhoto(const std::wstring& photoPath, const std::wstring& caption) {
    if (!optTelegramEnabled || optTelegramBotToken.empty() || optTelegramChatId.empty()) return false;
    std::wstring absPath = ResolvePhotoPath(photoPath);
    HANDLE hf = CreateFileW(absPath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        AppLog(L"TG", "FOTO no encontrada: " + WideToUtf8(absPath));
        return false;
    }
    LARGE_INTEGER sz; GetFileSizeEx(hf, &sz);
    if (sz.QuadPart <= 0 || sz.QuadPart > 10 * 1024 * 1024) {
        CloseHandle(hf);
        AppLog(L"TG", "FOTO invalida (tamano): " + WideToUtf8(absPath));
        return false;
    }
    std::vector<char> fileData((size_t)sz.QuadPart);
    DWORD read = 0;
    if (!ReadFile(hf, fileData.data(), (DWORD)fileData.size(), &read, NULL) || read != fileData.size()) {
        CloseHandle(hf);
        AppLog(L"TG", "FOTO error lectura: " + WideToUtf8(absPath));
        return false;
    }
    CloseHandle(hf);

    // Construir multipart/form-data
    std::string boundary = "----RelojAlarmaBoundary" + std::to_string(GetTickCount64());
    std::string body;
    // chat_id
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"chat_id\"\r\n\r\n";
    body += WideToUtf8(optTelegramChatId) + "\r\n";
    // caption
    if (!caption.empty()) {
        body += "--" + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"caption\"\r\n\r\n";
        body += WideToUtf8(caption) + "\r\n";
    }
    // parse_mode
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"parse_mode\"\r\n\r\n";
    body += "HTML\r\n";
    // photo
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"photo\"; filename=\"foto.jpg\"\r\n";
    body += "Content-Type: image/jpeg\r\n\r\n";
    body.append(fileData.data(), fileData.size());
    body += "\r\n--" + boundary + "--\r\n";

    std::wstring fullPath = L"/bot" + optTelegramBotToken + L"/sendPhoto";
    AppLog(L"TG", "POST sendPhoto (" + std::to_string((int)fileData.size()) + " bytes) caption=" + WideToUtf8(caption));
    HINTERNET hS = WinHttpOpen(L"RelojAlarma/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hS) return false;
    WinHttpSetTimeouts(hS, 5000, 5000, 15000, 15000);
    HINTERNET hC = WinHttpConnect(hS, L"api.telegram.org", INTERNET_DEFAULT_HTTPS_PORT, 0);
    bool ok = false;
    if (hC) {
        HINTERNET hR = WinHttpOpenRequest(hC, L"POST", fullPath.c_str(), nullptr,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE);
        if (hR) {
            std::wstring hdr = L"Content-Type: multipart/form-data; boundary=" + Utf8ToWide(boundary) + L"\r\n";
            if (WinHttpSendRequest(hR, hdr.c_str(), (DWORD)-1,
                                   (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) &&
                WinHttpReceiveResponse(hR, nullptr)) {
                std::string resp;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hR, &avail) && avail > 0) {
                    std::vector<char> buf(avail + 1, 0); DWORD rd = 0;
                    if (WinHttpReadData(hR, buf.data(), avail, &rd) && rd > 0) resp.append(buf.data(), rd);
                }
                ok = TelegramResponseOk(resp);
                if (!ok) AppLog(L"TG", "FALLO sendPhoto resp: " + resp);
            }
            WinHttpCloseHandle(hR);
        }
        WinHttpCloseHandle(hC);
    }
    WinHttpCloseHandle(hS);
    return ok;
}

bool TelegramSendMediaGroup(const std::vector<std::wstring>& photoPaths, const std::wstring& caption) {
    if (!optTelegramEnabled || optTelegramBotToken.empty() || optTelegramChatId.empty()) return false;
    if (photoPaths.empty()) return false;
    if (photoPaths.size() == 1) return TelegramSendPhoto(photoPaths[0], caption);

    std::string boundary = "----RelojAlarmaAlbum" + std::to_string(GetTickCount64());
    std::string body;
    std::string mediaJson = "[";
    int attachedCount = 0;

    for (size_t i = 0; i < photoPaths.size() && attachedCount < 10; ++i) {
        std::wstring absPath = ResolvePhotoPath(photoPaths[i]);
        HANDLE hf = CreateFileW(absPath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf == INVALID_HANDLE_VALUE) continue;
        LARGE_INTEGER sz; GetFileSizeEx(hf, &sz);
        if (sz.QuadPart <= 0 || sz.QuadPart > 10 * 1024 * 1024) { CloseHandle(hf); continue; }
        std::vector<char> fileData((size_t)sz.QuadPart);
        DWORD read = 0;
        if (!ReadFile(hf, fileData.data(), (DWORD)fileData.size(), &read, NULL) || read != fileData.size()) { CloseHandle(hf); continue; }
        CloseHandle(hf);

        std::string fieldName = "photo" + std::to_string(attachedCount);
        if (attachedCount > 0) mediaJson += ",";
        mediaJson += "{\"type\":\"photo\",\"media\":\"attach://" + fieldName + "\"";
        if (attachedCount == 0 && !caption.empty()) {
            std::string capUtf8 = WideToUtf8(caption);
            std::string escCap;
            for (char c : capUtf8) {
                if (c == '"') escCap += "\\\"";
                else if (c == '\\') escCap += "\\\\";
                else if (c == '\n') escCap += "\\n";
                else if (c != '\r') escCap += c;
            }
            mediaJson += ",\"caption\":\"" + escCap + "\",\"parse_mode\":\"HTML\"";
        }
        mediaJson += "}";

        body += "--" + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"" + fieldName + "\"; filename=\"" + fieldName + ".jpg\"\r\n";
        body += "Content-Type: image/jpeg\r\n\r\n";
        body.append(fileData.data(), fileData.size());
        body += "\r\n";
        attachedCount++;
    }
    mediaJson += "]";

    if (attachedCount == 0) return false;
    if (attachedCount == 1) return TelegramSendPhoto(photoPaths[0], caption);

    std::string headerFields;
    headerFields += "--" + boundary + "\r\n";
    headerFields += "Content-Disposition: form-data; name=\"chat_id\"\r\n\r\n";
    headerFields += WideToUtf8(optTelegramChatId) + "\r\n";
    headerFields += "--" + boundary + "\r\n";
    headerFields += "Content-Disposition: form-data; name=\"media\"\r\n\r\n";
    headerFields += mediaJson + "\r\n";

    std::string fullBody = headerFields + body + "--" + boundary + "--\r\n";

    std::wstring fullPath = L"/bot" + optTelegramBotToken + L"/sendMediaGroup";
    AppLog(L"TG", "POST sendMediaGroup (" + std::to_string(attachedCount) + " fotos) caption=" + WideToUtf8(caption));
    HINTERNET hS = WinHttpOpen(L"RelojAlarma/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hS) return false;
    WinHttpSetTimeouts(hS, 5000, 5000, 20000, 20000);
    HINTERNET hC = WinHttpConnect(hS, L"api.telegram.org", INTERNET_DEFAULT_HTTPS_PORT, 0);
    bool ok = false;
    if (hC) {
        HINTERNET hR = WinHttpOpenRequest(hC, L"POST", fullPath.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hR) {
            std::wstring hdr = L"Content-Type: multipart/form-data; boundary=" + Utf8ToWide(boundary) + L"\r\n";
            if (WinHttpSendRequest(hR, hdr.c_str(), (DWORD)-1, (LPVOID)fullBody.data(), (DWORD)fullBody.size(), (DWORD)fullBody.size(), 0) &&
                WinHttpReceiveResponse(hR, nullptr)) {
                std::string resp;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hR, &avail) && avail > 0) {
                    std::vector<char> buf(avail + 1, 0); DWORD rd = 0;
                    if (WinHttpReadData(hR, buf.data(), avail, &rd) && rd > 0) resp.append(buf.data(), rd);
                }
                ok = TelegramResponseOk(resp);
                if (!ok) AppLog(L"TG", "FALLO sendMediaGroup resp: " + resp);
            }
            WinHttpCloseHandle(hR);
        }
        WinHttpCloseHandle(hC);
    }
    WinHttpCloseHandle(hS);
    return ok;
}

bool TelegramNotifyAlarmWithMeds(const std::wstring& alarmText,
                                 const std::vector<std::pair<std::wstring, std::vector<std::wstring>>>& groups)
{
    if (!optTelegramEnabled) return false;
    // Mensaje 1: texto principal
    std::wstring mainMsg = L"\xF0\x9F\x9A\xA8 <b>TOMA TU MEDICACI\xD3N</b> \xF0\x9F\x9A\xA8\n";
    if (!alarmText.empty()) mainMsg += L"<i>" + alarmText + L"</i>\n";
    mainMsg += L"\x23F0 ";
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t tbuf[64];
    swprintf_s(tbuf, L"%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    mainMsg += tbuf;
    TelegramSendMessage(mainMsg);

    // Mensajes 2..N: uno por grupo con nombre + fotos
    for (const auto& g : groups) {
        std::wstring name = g.first.empty() ? L"Medicamento" : g.first;
        std::wstring caption = L"\xF0\x9F\x92\x8A <b>" + name + L"</b>";
        if (g.second.empty()) {
            TelegramSendMessage(caption);
        } else {
            for (const auto& photo : g.second) {
                TelegramSendPhoto(photo, caption);
            }
        }
    }
    return true;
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