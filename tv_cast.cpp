#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include "tv_cast.h"
#include "alarm_manager.h"
#include <objidl.h>
#include <uiautomation.h>
#pragma comment(lib, "oleaut32.lib")
#include <ole2.h>
#include <gdiplus.h>
#pragma comment(lib, "ole32.lib")
#include <thread>
#include <vector>
#include <set>
#include <mutex>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "gdiplus.lib")

bool optTvEnabled = false;
std::wstring optTvName = L"";
std::vector<std::wstring> optTvMacs;

static bool serverRunning = false;
static std::vector<char> currentAlarmJpeg;
static std::mutex jpegMutex;
static std::wstring exeBaseDir = L"";

static std::string WideToUtf8Tv(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::vector<char> buf(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, buf.data(), size, NULL, NULL);
    return std::string(buf.data());
}

static int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<BYTE> buf(size);
    Gdiplus::ImageCodecInfo* pInfo = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(num, size, pInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pInfo[j].MimeType, format) == 0) {
            *pClsid = pInfo[j].Clsid;
            return (int)j;
        }
    }
    return -1;
}

static void RenderAlarmToJpegBytes(int alarmIndex, const std::wstring& alertText) {
    const int W = 1920, H = 1080;
    Gdiplus::Bitmap bmp(W, H, PixelFormat24bppRGB);
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

    Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, 150, 15, 15));
    g.FillRectangle(&bgBrush, 0, 0, W, H);

    Gdiplus::Pen borderPen(Gdiplus::Color(255, 255, 220, 80), 8.0f);
    g.DrawRectangle(&borderPen, 30, 30, W - 60, H - 60);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 255, 255, 255));
    Gdiplus::SolidBrush yellowBr(Gdiplus::Color(255, 255, 245, 100));

    bool hasGroups = (alarmIndex >= 0 && alarmIndex < (int)alarms.size() && !alarms.at(alarmIndex).medGroups.empty());

    if (!hasGroups) {
        Gdiplus::Font titleFont(&ff, 88, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::RectF rText(60, 60, W - 120, H - 120);
        g.DrawString(alertText.c_str(), -1, &titleFont, rText, &sf, &whiteBr);
    } else {
        Gdiplus::Font titleFont(&ff, 64, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::RectF rText(60, 45, W - 120, 260);
        g.DrawString(alertText.c_str(), -1, &titleFont, rText, &sf, &whiteBr);

        const auto& groups = alarms.at(alarmIndex).medGroups;
        int count = (int)groups.size();
        int gap = 30;
        int colW = (W - 120 - gap * (count - 1)) / count;
        int topY = 330, botY = H - 60;

        Gdiplus::Font grpFont(&ff, 44, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush cardBr(Gdiplus::Color(255, 120, 12, 12));

        for (int i = 0; i < count; ++i) {
            int cx = 60 + i * (colW + gap);
            g.FillRectangle(&cardBr, cx, topY, colW, botY - topY);
            g.DrawRectangle(&borderPen, cx, topY, colW, botY - topY);

            Gdiplus::RectF rName((float)cx + 10, (float)topY + 10, (float)colW - 20, 65);
            g.DrawString(groups.at(i).name.c_str(), -1, &grpFont, rName, &sf, &yellowBr);

            int pCount = (int)groups.at(i).photos.size();
            if (pCount > 0) {
                int slotH = ((botY - topY - 95) - 15 * (pCount - 1)) / pCount;
                for (int p = 0; p < pCount; ++p) {
                    std::wstring rel = groups.at(i).photos.at(p);
                    std::wstring fullP = (rel.find(L':') != std::wstring::npos) ? rel : (exeBaseDir + rel);
                    Gdiplus::Image img(fullP.c_str());
                    if (img.GetLastStatus() == Gdiplus::Ok && img.GetWidth() > 0 && img.GetHeight() > 0) {
                        int rw = colW - 30, rh = (std::max)(40, slotH);
                        double sc = (std::min)((double)rw / img.GetWidth(), (double)rh / img.GetHeight());
                        int dw = (int)(img.GetWidth() * sc), dh = (int)(img.GetHeight() * sc);
                        int py = topY + 85 + p * (slotH + 15);
                        g.DrawImage(&img, cx + 15 + (rw - dw) / 2, py + (rh - dh) / 2, dw, dh);
                    }
                }
            }
        }
    }

    IStream* pStream = nullptr;
    if (CreateStreamOnHGlobal(NULL, TRUE, &pStream) == S_OK) {
        CLSID jpgClsid;
        if (GetEncoderClsid(L"image/jpeg", &jpgClsid) >= 0) {
            bmp.Save(pStream, &jpgClsid, NULL);
            STATSTG stg = {};
            pStream->Stat(&stg, STATFLAG_NONAME);
            ULONG sz = (ULONG)stg.cbSize.QuadPart;
            LARGE_INTEGER zero = {};
            pStream->Seek(zero, STREAM_SEEK_SET, NULL);
            std::vector<char> bytes(sz);
            ULONG readBytes = 0;
            pStream->Read(bytes.data(), sz, &readBytes);
            std::lock_guard<std::mutex> lk(jpegMutex);
            currentAlarmJpeg = std::move(bytes);
        }
        pStream->Release();
    }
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

static std::string currentAlarmHtmlPage = "";

static void BuildAlarmHtmlPage(int alarmIndex, const std::wstring& alertText) {
    std::string html = "<!DOCTYPE html><html><head><meta charset='utf-8'><meta http-equiv='refresh' content='5'>"
                       "<style>body{background:#960f0f;color:#fff;font-family:Segoe UI,sans-serif;text-align:center;margin:0;padding:30px;}"
                       "h1{font-size:68px;margin:10px 0 25px 0;text-shadow:2px 2px 8px #000;}"
                       ".grid{display:flex;justify-content:center;gap:30px;flex-wrap:wrap;}"
                       ".card{background:#780a0a;border:4px solid #ffd264;border-radius:16px;padding:18px;min-width:280px;}"
                       ".card h2{color:#fff564;font-size:44px;margin:0 0 12px 0;}"
                       ".card img{display:block;max-height:250px;max-width:350px;margin:10px auto;border-radius:8px;}</style></head><body>";

    std::string utf8Alert = WideToUtf8Tv(alertText);
    std::string escAlert;
    for (char c : utf8Alert) {
        if (c == '&') escAlert += "&amp;";
        else if (c == '<') escAlert += "&lt;";
        else if (c == '>') escAlert += "&gt;";
        else if (c == '\n') escAlert += "<br>";
        else escAlert += c;
    }
    html += "<h1>" + escAlert + "</h1><div class='grid'>";

    if (alarmIndex >= 0 && alarmIndex < (int)alarms.size()) {
        for (const auto& g : alarms.at(alarmIndex).medGroups) {
            std::string gName = WideToUtf8Tv(g.name);
            html += "<div class='card'><h2>" + gName + "</h2>";
            for (const auto& ph : g.photos) {
                std::string pUtf8 = WideToUtf8Tv(ph);
                for (char& ch : pUtf8) if (ch == '\\') ch = '/';
                html += "<img src='/" + pUtf8 + "'>";
            }
            html += "</div>";
        }
    }
    html += "</div></body></html>";
    currentAlarmHtmlPage = html;
}

static void SendWebSocketTextFrame(SOCKET s, const std::string& payload) {
    std::vector<unsigned char> frame;
    frame.push_back(0x81); // FIN + Text frame
    size_t len = payload.size();
    if (len <= 125) {
        frame.push_back((unsigned char)(0x80 | len));
    } else {
        frame.push_back(0x80 | 126);
        frame.push_back((unsigned char)((len >> 8) & 0xFF));
        frame.push_back((unsigned char)(len & 0xFF));
    }
    unsigned char mask[4] = { 0x12, 0x34, 0x56, 0x78 };
    for (int i = 0; i < 4; ++i) frame.push_back(mask[i]);
    for (size_t i = 0; i < len; ++i) {
        frame.push_back((unsigned char)(payload[i] ^ mask[i % 4]));
    }
    send(s, (const char*)frame.data(), (int)frame.size(), 0);
}

static void TrySamsungAndLgWebSocketPrompt(const std::string& tvIp, const std::string& alarmWebUrl) {
    // 1. Samsung Tizen (puerto 8001): dispara el aviso de permiso en pantalla
    {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s != INVALID_SOCKET) {
            DWORD to = 1200;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
            sockaddr_in sa = {};
            sa.sin_family = AF_INET;
            sa.sin_port = htons(8001);
            sa.sin_addr.s_addr = inet_addr(tvIp.c_str());
            if (connect(s, (sockaddr*)&sa, sizeof(sa)) == 0) {
                std::string hs =
                    "GET /api/v2/channels/samsung.remote.control?name=UmVsb2pBbGFybWE= HTTP/1.1\r\n"
                    "Host: " + tvIp + ":8001\r\n"
                    "Upgrade: websocket\r\n"
                    "Connection: Upgrade\r\n"
                    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                    "Sec-WebSocket-Version: 13\r\n\r\n";
                send(s, hs.c_str(), (int)hs.size(), 0);
                char buf[1024];
                recv(s, buf, sizeof(buf), 0);
                // Abrir navegador en Samsung con la URL de la alarma
                std::string openBrowser = "{\"method\":\"ms.channel.emit\",\"params\":{\"event\":\"ed.apps.launch\",\"to\":\"host\",\"data\":{\"appId\":\"org.tizen.browser\",\"action_type\":\"NATIVE_LAUNCH\",\"metaTag\":\"" + alarmWebUrl + "\"}}}";
                SendWebSocketTextFrame(s, openBrowser);
                Sleep(400);
            }
            closesocket(s);
        }
    }

    // 2. LG webOS (puerto 3000): dispara solicitud de permiso en pantalla y abre navegador
    {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s != INVALID_SOCKET) {
            DWORD to = 1200;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
            sockaddr_in sa = {};
            sa.sin_family = AF_INET;
            sa.sin_port = htons(3000);
            sa.sin_addr.s_addr = inet_addr(tvIp.c_str());
            if (connect(s, (sockaddr*)&sa, sizeof(sa)) == 0) {
                std::string hs =
                    "GET / HTTP/1.1\r\n"
                    "Host: " + tvIp + ":3000\r\n"
                    "Upgrade: websocket\r\n"
                    "Connection: Upgrade\r\n"
                    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                    "Sec-WebSocket-Version: 13\r\n\r\n";
                send(s, hs.c_str(), (int)hs.size(), 0);
                char buf[1024];
                recv(s, buf, sizeof(buf), 0);
                std::string reg = "{\"type\":\"register\",\"id\":\"reg_1\",\"payload\":{\"forcePairing\":false,\"pairingType\":\"PROMPT\",\"manifest\":{\"manifestVersion\":1,\"permissions\":[\"LAUNCH\",\"CONTROL_DISPLAY\"]}}}";
                SendWebSocketTextFrame(s, reg);
                Sleep(500);
                std::string launch = "{\"type\":\"request\",\"id\":\"open_1\",\"uri\":\"ssap://system.launcher/open\",\"payload\":{\"target\":\"" + alarmWebUrl + "\"}}";
                SendWebSocketTextFrame(s, launch);
                Sleep(300);
            }
            closesocket(s);
        }
    }
}
static void EnsureTvHttpServer() {
    if (serverRunning) return;
    serverRunning = true;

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
            char req[1024] = {};
            recv(cli, req, sizeof(req) - 1, 0);

            std::vector<char> bodyCopy;
            {
                std::lock_guard<std::mutex> lk(jpegMutex);
                bodyCopy = currentAlarmJpeg;
            }

            std::string hdr =
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: image/jpeg\r\n"
                "transferMode.dlna.org: Interactive\r\n"
                "contentFeatures.dlna.org: DLNA.ORG_PN=JPEG_LRG;DLNA.ORG_OP=01;DLNA.ORG_FLAGS=00D00000000000000000000000000000\r\n"
                "Content-Length: " + std::to_string(bodyCopy.size()) + "\r\n"
                "Connection: close\r\n\r\n";
            send(cli, hdr.c_str(), (int)hdr.size(), 0);
            if (!bodyCopy.empty()) {
                send(cli, bodyCopy.data(), (int)bodyCopy.size(), 0);
            }
            closesocket(cli);
        }
    }).detach();
}

static std::string HttpGetRaw(const std::string& host, int port, const std::string& path) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return "";
    DWORD to = 2000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons((u_short)port);
    sa.sin_addr.s_addr = inet_addr(host.c_str());
    if (connect(s, (sockaddr*)&sa, sizeof(sa)) != 0) { closesocket(s); return ""; }

    std::string req = "GET " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) + "\r\nConnection: close\r\n\r\n";
    send(s, req.c_str(), (int)req.size(), 0);
    std::string resp;
    char buf[2048];
    int n;
    while ((n = recv(s, buf, sizeof(buf), 0)) > 0) resp.append(buf, n);
    closesocket(s);
    return resp;
}

static void SendSoapAction(const std::string& host, int port, const std::string& controlPath, const std::string& action, const std::string& bodyXml) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return;
    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons((u_short)port);
    sa.sin_addr.s_addr = inet_addr(host.c_str());
    if (connect(s, (sockaddr*)&sa, sizeof(sa)) == 0) {
        std::string soap =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\">"
            "<s:Body>" + bodyXml + "</s:Body></s:Envelope>";
        std::string req =
            "POST " + controlPath + " HTTP/1.1\r\n"
            "Host: " + host + ":" + std::to_string(port) + "\r\n"
            "Content-Type: text/xml; charset=\"utf-8\"\r\n"
            "SOAPACTION: \"urn:schemas-upnp-org:service:AVTransport:1#" + action + "\"\r\n"
            "Content-Length: " + std::to_string(soap.size()) + "\r\n\r\n" + soap;
        send(s, req.c_str(), (int)req.size(), 0);
        char tmp[512];
        recv(s, tmp, sizeof(tmp), 0);
    }
    closesocket(s);
}
static void DiscoverAndCastImageToLanTvs(const std::string& jpgUrl) {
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
        "ST: ssdp:all\r\n\r\n";

    sendto(udp, msearch, (int)strlen(msearch), 0, (sockaddr*)&mcast, sizeof(mcast));

    std::set<std::string> locations;
    char buf[2048];
    sockaddr_in sender = {};
    int senderLen = sizeof(sender);

    while (true) {
        int r = recvfrom(udp, buf, sizeof(buf) - 1, 0, (sockaddr*)&sender, &senderLen);
        if (r <= 0) break;
        buf[r] = '\0';
        std::string resp(buf, r);
        size_t locPos = resp.find("LOCATION:");
        if (locPos == std::string::npos) locPos = resp.find("location:");
        if (locPos != std::string::npos) {
            size_t start = resp.find("http://", locPos);
            size_t end = resp.find_first_of("\r\n", start);
            if (start != std::string::npos && end != std::string::npos) {
                locations.insert(resp.substr(start, end - start));
            }
        }
    }
    closesocket(udp);

    for (const auto& loc : locations) {
        std::string rest = loc.substr(7);
        size_t slash = rest.find('/');
        std::string hostPort = (slash != std::string::npos) ? rest.substr(0, slash) : rest;
        std::string xmlPath = (slash != std::string::npos) ? rest.substr(slash) : "/";
        size_t colon = hostPort.find(':');
        std::string tvIp = (colon != std::string::npos) ? hostPort.substr(0, colon) : hostPort;
        int tvPort = (colon != std::string::npos) ? atoi(hostPort.substr(colon + 1).c_str()) : 80;

        std::string xml = HttpGetRaw(tvIp, tvPort, xmlPath);
        std::string ctrlUrl = "/upnp/control/AVTransport1";
        size_t avPos = xml.find("AVTransport");
        if (avPos != std::string::npos) {
            size_t cStart = xml.find("<controlURL>", avPos);
            size_t cEnd = xml.find("</controlURL>", cStart);
            if (cStart != std::string::npos && cEnd != std::string::npos) {
                ctrlUrl = xml.substr(cStart + 12, cEnd - (cStart + 12));
                if (!ctrlUrl.empty() && ctrlUrl[0] != '/') ctrlUrl = "/" + ctrlUrl;
            }
        }

        std::string meta =
            "&lt;DIDL-Lite xmlns=&quot;urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/&quot; "
            "xmlns:dc=&quot;http://purl.org; "
            "xmlns:upnp=&quot;urn:schemas-upnp-org:metadata-1-0/upnp/&quot;&gt;"
            "&lt;item id=&quot;0&quot; parentID=&quot;-1&quot; restricted=&quot;1&quot;&gt;"
            "&lt;dc:title&gt;Alarma&lt;/dc:title&gt;"
            "&lt;upnp:class&gt;object.item.imageItem.photo&lt;/upnp:class&gt;"
            "&lt;res protocolInfo=&quot;http-get:*:image/jpeg:DLNA.ORG_PN=JPEG_LRG;DLNA.ORG_OP=01&quot;&gt;" + jpgUrl + "&lt;/res&gt;"
            "&lt;/item&gt;&lt;/DIDL-Lite&gt;";

        std::string setUriBody =
            "<u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
            "<InstanceID>0</InstanceID><CurrentURI>" + jpgUrl + "</CurrentURI><CurrentURIMetaData>" + meta + "</CurrentURIMetaData>"
            "</u:SetAVTransportURI>";

        std::string playBody =
            "<u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
            "<InstanceID>0</InstanceID><Speed>1</Speed></u:Play>";

        // Enviar también vía DIAL (Xiaomi Fire TV / Android TV / Chromecast / Roku) y WebSockets (Samsung / LG)
        std::string webUrl = jpgUrl;
        size_t jpgPos = webUrl.find("/alarm.jpg");
        if (jpgPos != std::string::npos) webUrl = webUrl.substr(0, jpgPos + 1);

        // 1. DIAL (puerto 8008 / 8009 / 8060): lanzar receptor/navegador en Fire TV / Android TV / Chromecast
        int dialPorts[3] = { 8008, 8009, 8060 };
        for (int dp : dialPorts) {
            SOCKET ds = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (ds != INVALID_SOCKET) {
                DWORD dto = 1000;
                setsockopt(ds, SOL_SOCKET, SO_RCVTIMEO, (char*)&dto, sizeof(dto));
                sockaddr_in dsa = {};
                dsa.sin_family = AF_INET;
                dsa.sin_port = htons((u_short)dp);
                dsa.sin_addr.s_addr = inet_addr(tvIp.c_str());
                if (connect(ds, (sockaddr*)&dsa, sizeof(dsa)) == 0) {
                    // Intentar lanzar app de navegador o YouTube/ChromeCast receiver en Fire TV / Android TV
                    const char* apps[3] = { "/apps/ChromeCast", "/apps/AmazonSilk", "/apps/Browser" };
                    for (const char* appPath : apps) {
                        std::string body = "url=" + webUrl;
                        std::string post = "POST " + std::string(appPath) + " HTTP/1.1\r\nHost: " + tvIp + ":" + std::to_string(dp) + "\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
                        send(ds, post.c_str(), (int)post.size(), 0);
                    }
                }
                closesocket(ds);
            }
        }

        // 2. Samsung Tizen y LG webOS (dispara aviso de permiso en pantalla)
        TrySamsungAndLgWebSocketPrompt(tvIp, webUrl);
        SendSoapAction(tvIp, tvPort, ctrlUrl, "SetAVTransportURI", setUriBody);
        Sleep(350);
        SendSoapAction(tvIp, tvPort, ctrlUrl, "Play", playBody);
    }
    WSACleanup();
}

static void AutoSelectMiracastDeviceAndPressEnter(const std::wstring& targetTvName) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IUIAutomation* pUia = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, (void**)&pUia)) && pUia) {
        std::wstring needle = targetTvName;
        for (auto& ch : needle) ch = towlower(ch);

        // Reintentar durante ~10 segundos mientras Windows descubre la TV inalámbrica
        for (int attempt = 0; attempt < 10; ++attempt) {
            Sleep(1000);
            IUIAutomationElement* pRoot = nullptr;
            if (FAILED(pUia->GetRootElement(&pRoot)) || !pRoot) continue;

            // Buscar elementos de tipo ListItem en la ventana activa de Conectar / Proyectar
            VARIANT varType;
            varType.vt = VT_I4;
            varType.lVal = UIA_ListItemControlTypeId;
            IUIAutomationCondition* pCond = nullptr;
            pUia->CreatePropertyCondition(UIA_ControlTypePropertyId, varType, &pCond);

            IUIAutomationElementArray* pFound = nullptr;
            if (pCond && SUCCEEDED(pRoot->FindAll(TreeScope_Descendants, pCond, &pFound)) && pFound) {
                int len = 0;
                pFound->get_Length(&len);
                bool clicked = false;
                for (int i = 0; i < len; ++i) {
                    IUIAutomationElement* pEl = nullptr;
                    if (SUCCEEDED(pFound->GetElement(i, &pEl)) && pEl) {
                        BSTR bName = nullptr;
                        if (SUCCEEDED(pEl->get_CurrentName(&bName)) && bName) {
                            std::wstring itemName(bName);
                            SysFreeString(bName);
                            std::wstring itemLower = itemName;
                            for (auto& ch : itemLower) ch = towlower(ch);

                            // Filtrar elementos del sistema y quedarse con TVs o coincidencia con optTvName
                            bool isTvMatch = (!needle.empty() && itemLower.find(needle) != std::wstring::npos);
                            bool isAnyWirelessDisplay = (needle.empty() &&
                                (itemLower.find(L"tv") != std::wstring::npos ||
                                 itemLower.find(L"xiaomi") != std::wstring::npos ||
                                 itemLower.find(L"fire") != std::wstring::npos ||
                                 itemLower.find(L"samsung") != std::wstring::npos ||
                                 itemLower.find(L"lg") != std::wstring::npos ||
                                 itemLower.find(L"bravia") != std::wstring::npos ||
                                 itemLower.find(L"pantalla") != std::wstring::npos));

                            if (isTvMatch || isAnyWirelessDisplay) {
                                pEl->SetFocus();
                                Sleep(150);
                                IUIAutomationInvokePattern* pInv = nullptr;
                                if (SUCCEEDED(pEl->GetCurrentPatternAs(UIA_InvokePatternId, IID_IUIAutomationInvokePattern, (void**)&pInv)) && pInv) {
                                    pInv->Invoke();
                                    pInv->Release();
                                }
                                // Enviar pulsación real de tecla ENTER por si el elemento requiere confirmación
                                INPUT inputs[2] = {};
                                inputs[0].type = INPUT_KEYBOARD;
                                inputs[0].ki.wVk = VK_RETURN;
                                inputs[1].type = INPUT_KEYBOARD;
                                inputs[1].ki.wVk = VK_RETURN;
                                inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
                                SendInput(2, inputs, sizeof(INPUT));
                                clicked = true;
                            }
                        }
                        pEl->Release();
                        if (clicked) break;
                    }
                }
                pFound->Release();
                if (clicked) {
                    if (pCond) pCond->Release();
                    pRoot->Release();
                    break;
                }
            }
            if (pCond) pCond->Release();
            pRoot->Release();
        }
        pUia->Release();
    }
    CoUninitialize();
}
static void SendAirPlayPhotoToIp(const std::string& tvIp, int port, const std::vector<char>& jpegBytes) {
    if (jpegBytes.empty()) return;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return;

    DWORD to = 2500;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));

    sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons((u_short)port);
    sa.sin_addr.s_addr = inet_addr(tvIp.c_str());

    if (connect(s, (sockaddr*)&sa, sizeof(sa)) == 0) {
        std::string req =
            "POST /photo HTTP/1.1\r\n"
            "Host: " + tvIp + ":" + std::to_string(port) + "\r\n"
            "User-Agent: MediaControl/1.0\r\n"
            "Content-Type: image/jpeg\r\n"
            "X-Apple-AssetKey: F92F9B91-954E-4D63-BB9A-EEC771ADE6E8\r\n"
            "X-Apple-Transition: Dissolve\r\n"
            "Content-Length: " + std::to_string(jpegBytes.size()) + "\r\n\r\n";

        send(s, req.c_str(), (int)req.size(), 0);
        send(s, jpegBytes.data(), (int)jpegBytes.size(), 0);

        char resp[512] = {};
        recv(s, resp, sizeof(resp) - 1, 0);
        // Mantener el socket abierto unos segundos para que AirPlay mantenga la foto en pantalla
        Sleep(15000);
    }
    closesocket(s);
}

static void DiscoverAndCastAirPlay() {
    std::vector<char> jpegCopy;
    {
        std::lock_guard<std::mutex> lk(jpegMutex);
        jpegCopy = currentAlarmJpeg;
    }
    if (jpegCopy.empty()) return;

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;

    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udp == INVALID_SOCKET) { WSACleanup(); return; }

    DWORD to = 2000;
    setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));

    sockaddr_in mcast = {};
    mcast.sin_family = AF_INET;
    mcast.sin_port = htons(5353);
    mcast.sin_addr.s_addr = inet_addr("224.0.0.251");

    // Consulta mDNS PTR para _airplay._tcp.local
    const unsigned char mdnsQuery[] = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x08, '_','a','i','r','p','l','a','y',
        0x04, '_','t','c','p',
        0x05, 'l','o','c','a','l',
        0x00,
        0x00, 0x0C, // QTYPE = PTR
        0x00, 0x01  // QCLASS = IN
    };

    sendto(udp, (const char*)mdnsQuery, sizeof(mdnsQuery), 0, (sockaddr*)&mcast, sizeof(mcast));

    std::set<std::string> airplayIps;
    char buf[2048];
    sockaddr_in sender = {};
    int senderLen = sizeof(sender);

    while (true) {
        int r = recvfrom(udp, buf, sizeof(buf), 0, (sockaddr*)&sender, &senderLen);
        if (r <= 0) break;
        std::string ip = inet_ntoa(sender.sin_addr);
        if (!ip.empty() && ip != "127.0.0.1") {
            airplayIps.insert(ip);
        }
    }
    closesocket(udp);

    for (const auto& ip : airplayIps) {
        std::thread([ip, jpegCopy]() {
            SendAirPlayPhotoToIp(ip, 7000, jpegCopy);
        }).detach();
    }
    WSACleanup();
}
void TriggerTvAlarmCast(int alarmIndex, const std::wstring& alertText) {
    if (!optTvEnabled) return;

    if (exeBaseDir.empty()) {
        wchar_t ep[MAX_PATH] = L"";
        GetModuleFileNameW(NULL, ep, MAX_PATH);
        std::wstring p(ep);
        size_t sp = p.find_last_of(L"\\/");
        exeBaseDir = (sp != std::wstring::npos) ? p.substr(0, sp + 1) : L"";
    }

    SendWakeOnLanAll();
    // Abrir proyección inalámbrica nativa de Windows (Miracast - compatible con Xiaomi Fire TV sin modo desarrollador)
    ShellExecuteW(NULL, L"open", L"ms-settings-connectabledevices:devicediscovery", NULL, NULL, SW_SHOWNORMAL);
    std::wstring savedName = optTvName;
    std::thread([savedName]() { AutoSelectMiracastDeviceAndPressEnter(savedName); }).detach();
    RenderAlarmToJpegBytes(alarmIndex, alertText);
    BuildAlarmHtmlPage(alarmIndex, alertText);
    EnsureTvHttpServer();

    std::thread([]() {
        for (int attempt = 0; attempt < 3; ++attempt) {
            Sleep(attempt == 0 ? 1500 : 4500);
            WSADATA wsa;
            WSAStartup(MAKEWORD(2, 2), &wsa);
            std::string lanIp = GetLocalLanIp();
            std::string jpgUrl = "http://" + lanIp + ":8765/alarm.jpg";
            WSACleanup();

            DiscoverAndCastAirPlay();
            DiscoverAndCastImageToLanTvs(jpgUrl);
        }
    }).detach();
}