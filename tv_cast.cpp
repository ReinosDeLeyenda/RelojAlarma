#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include "tv_cast.h"
#include "alarm_manager.h"
#include <thread>
#include <vector>
#include <set>
#include <fstream>
#include <sstream>
#include <cstdio>

#pragma comment(lib, "ws2_32.lib")

bool optTvEnabled = false;
std::vector<std::wstring> optTvMacs;

static bool serverRunning = false;
static std::string currentAlarmHtml = "";
static std::wstring exeBaseDir = L"";

static std::string WideToUtf8Tv(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::vector<char> buf(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, buf.data(), size, NULL, NULL);
    return std::string(buf.data());
}

static std::string HtmlEscape(const std::wstring& ws) {
    std::string s = WideToUtf8Tv(ws);
    std::string out;
    for (char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\n') out += "<br>";
        else out += c;
    }
    return out;
}

static std::string GetLocalLanIp() {
    char host[256] = {};
    if (gethostname(host, sizeof(host)) != 0) return "127.0.0.1";
    addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0) return "127.0.0.1";
    std::string ip = "127.0.0.1";
    for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
        sockaddr_in* sa = (sockaddr_in*)p->ai_addr;
        std::string cand = inet_ntoa(sa->sin_addr);
        if (cand.find("192.168.") == 0 || cand.find("10.") == 0 || cand.find("172.") == 0) {
            ip = cand;
            break;
        }
    }
    freeaddrinfo(res);
    return ip;
}

void SendWakeOnLan(const std::wstring& macStr) {
    std::vector<unsigned char> macBytes;
    unsigned int val = 0;
    std::string clean;
    for (wchar_t c : macStr) {
        if ((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F')) {
            clean += (char)c;
        }
    }
    if (clean.size() != 12) return;
    for (size_t i = 0; i < 12; i += 2) {
        sscanf_s(clean.substr(i, 2).c_str(), "%02x", &val);
        macBytes.push_back((unsigned char)val);
    }

    unsigned char packet[102];
    for (int i = 0; i < 6; ++i) packet[i] = 0xFF;
    for (int i = 1; i <= 16; ++i) {
        for (int j = 0; j < 6; ++j) packet[i * 6 + j] = macBytes[j];
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock != INVALID_SOCKET) {
        BOOL bcast = TRUE;
        setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (char*)&bcast, sizeof(bcast));
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(9);
        addr.sin_addr.s_addr = INADDR_BROADCAST;
        sendto(sock, (char*)packet, sizeof(packet), 0, (sockaddr*)&addr, sizeof(addr));
        closesocket(sock);
    }
    WSACleanup();
}
void SendWakeOnLanAll() {
    for (const auto& mac : optTvMacs) {
        if (!mac.empty()) {
            for (int k = 0; k < 3; ++k) SendWakeOnLan(mac);
        }
    }
}
static void EnsureTvHttpServer() {
    if (serverRunning) return;
    serverRunning = true;

    wchar_t ep[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, ep, MAX_PATH);
    std::wstring p(ep);
    size_t sp = p.find_last_of(L"\\/");
    exeBaseDir = (sp != std::wstring::npos) ? p.substr(0, sp + 1) : L"";

    std::thread([]() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        SOCKET srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in sin = {};
        sin.sin_family = AF_INET;
        sin.sin_addr.s_addr = INADDR_ANY;
        sin.sin_port = htons(8765);
        if (bind(srv, (sockaddr*)&sin, sizeof(sin)) != 0) {
            closesocket(srv);
            return;
        }
        listen(srv, 5);

        while (true) {
            SOCKET cli = accept(srv, NULL, NULL);
            if (cli == INVALID_SOCKET) continue;
            char req[2048] = {};
            int n = recv(cli, req, sizeof(req) - 1, 0);
            if (n > 0) {
                std::string rStr(req, n);
                if (rStr.find("GET /imagenes/") == 0) {
                    size_t endP = rStr.find(' ', 14);
                    std::string rel = (endP != std::string::npos) ? rStr.substr(14, endP - 14) : "";
                    std::wstring fPath = exeBaseDir + L"imagenes\\" + std::wstring(rel.begin(), rel.end());
                    std::ifstream f(fPath, std::ios::binary);
                    if (f.is_open()) {
                        std::ostringstream ss;
                        ss << f.rdbuf();
                        std::string body = ss.str();
                        std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
                        send(cli, hdr.c_str(), (int)hdr.size(), 0);
                        send(cli, body.c_str(), (int)body.size(), 0);
                    }
                } else {
                    std::string body = currentAlarmHtml;
                    std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
                    send(cli, hdr.c_str(), (int)hdr.size(), 0);
                    send(cli, body.c_str(), (int)body.size(), 0);
                }
            }
            closesocket(cli);
        }
    }).detach();
}

static void DiscoverAndCastToLanTvs(const std::string& targetUrl) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;

    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udp == INVALID_SOCKET) { WSACleanup(); return; }

    DWORD timeout = 2500;
    setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeout, sizeof(timeout));

    sockaddr_in mcast = {};
    mcast.sin_family = AF_INET;
    mcast.sin_port = htons(1900);
    mcast.sin_addr.s_addr = inet_addr("239.255.255.250");

    const char* msearch =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 2\r\n"
        "ST: urn:schemas-upnp-org:service:AVTransport:1\r\n\r\n";

    sendto(udp, msearch, (int)strlen(msearch), 0, (sockaddr*)&mcast, sizeof(mcast));

    std::set<std::string> discoveredIps;
    char buf[2048];
    sockaddr_in sender = {};
    int senderLen = sizeof(sender);

    while (true) {
        int r = recvfrom(udp, buf, sizeof(buf) - 1, 0, (sockaddr*)&sender, &senderLen);
        if (r <= 0) break;
        std::string tvIp = inet_ntoa(sender.sin_addr);
        if (!tvIp.empty() && tvIp != "127.0.0.1") {
            discoveredIps.insert(tvIp);
        }
    }
    closesocket(udp);

    int commonPorts[4] = { 9197, 7676, 8060, 52235 };
    for (const auto& tvIpStr : discoveredIps) {
        for (int port : commonPorts) {
            SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            sockaddr_in sa = {};
            sa.sin_family = AF_INET;
            sa.sin_port = htons((u_short)port);
            sa.sin_addr.s_addr = inet_addr(tvIpStr.c_str());
            if (connect(s, (sockaddr*)&sa, sizeof(sa)) == 0) {
                std::string soap =
                    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                    "<s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\">"
                    "<s:Body><u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
                    "<InstanceID>0</InstanceID><CurrentURI>" + targetUrl + "</CurrentURI><CurrentURIMetaData></CurrentURIMetaData>"
                    "</u:SetAVTransportURI></s:Body></s:Envelope>";
                std::string req =
                    "POST /upnp/control/AVTransport1 HTTP/1.1\r\n"
                    "Host: " + tvIpStr + ":" + std::to_string(port) + "\r\n"
                    "Content-Type: text/xml; charset=\"utf-8\"\r\n"
                    "SOAPACTION: \"urn:schemas-upnp-org:service:AVTransport:1#SetAVTransportURI\"\r\n"
                    "Content-Length: " + std::to_string(soap.size()) + "\r\n\r\n" + soap;
                send(s, req.c_str(), (int)req.size(), 0);
            }
            closesocket(s);
        }
    }
    WSACleanup();
}

void TriggerTvAlarmCast(int alarmIndex, const std::wstring& alertText) {
    if (!optTvEnabled) return;

    SendWakeOnLanAll();

    EnsureTvHttpServer();
    std::string html = "<!DOCTYPE html><html><head><meta charset='utf-8'><meta http-equiv='refresh' content='5'>"
                       "<style>body{background:#960f0f;color:#fff;font-family:Segoe UI,sans-serif;text-align:center;margin:0;padding:30px;}"
                       "h1{font-size:64px;margin:10px 0 25px 0;text-shadow:2px 2px 8px #000;}"
                       ".grid{display:flex;justify-content:center;gap:30px;flex-wrap:wrap;}"
                       ".card{background:#780a0a;border:4px solid #ffd264;border-radius:16px;padding:18px;min-width:280px;}"
                       ".card h2{color:#fff564;font-size:42px;margin:0 0 12px 0;}"
                       ".card img{display:block;max-height:240px;max-width:340px;margin:10px auto;border-radius:8px;}</style></head><body>";
    html += "<h1>" + HtmlEscape(alertText) + "</h1><div class='grid'>";

    if (alarmIndex >= 0 && alarmIndex < (int)alarms.size()) {
        for (const auto& g : alarms.at(alarmIndex).medGroups) {
            html += "<div class='card'><h2>" + HtmlEscape(g.name) + "</h2>";
            for (const auto& ph : g.photos) {
                std::string pUtf8 = WideToUtf8Tv(ph);
                for (char& ch : pUtf8) if (ch == '\\') ch = '/';
                html += "<img src='/" + pUtf8 + "'>";
            }
            html += "</div>";
        }
    }
    html += "</div></body></html>";
    currentAlarmHtml = html;

    std::thread([]() {
        Sleep(3000);
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        std::string lanIp = GetLocalLanIp();
        std::string targetUrl = "http://" + lanIp + ":8765/";
        WSACleanup();

        DiscoverAndCastToLanTvs(targetUrl);
    }).detach();
}