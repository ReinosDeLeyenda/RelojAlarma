#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "tv_cast.h"
#include "alarm_manager.h"
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include <thread>
#include <vector>
#include <set>
#include <map>
#include <mutex>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdio>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")

bool optTvEnabled = false;
std::wstring optTvName = L"";
std::vector<std::wstring> optTvMacs;

static bool wsaInitialized = false;
static bool serverRunning = false;
static std::vector<char> currentAlarmJpeg;
static std::mutex jpegMutex;
static std::wstring exeBaseDir = L"";

static void EnsureWinsock() {
    if (!wsaInitialized) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
            wsaInitialized = true;
        }
    }
}

static std::string WideToUtf8Tv(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::vector<char> buf(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, buf.data(), size, NULL, NULL);
    return std::string(buf.data());
}

// Obtiene todas las IPs locales y direcciones de broadcast de las tarjetas de red activas
static std::vector<std::pair<ULONG, ULONG>> GetLanInterfaces() {
    std::vector<std::pair<ULONG, ULONG>> list;
    ULONG bufLen = 15000;
    std::vector<BYTE> buf(bufLen);
    PIP_ADAPTER_INFO pAdapterInfo = (PIP_ADAPTER_INFO)buf.data();
    if (GetAdaptersInfo(pAdapterInfo, &bufLen) == ERROR_BUFFER_OVERFLOW) {
        buf.resize(bufLen);
        pAdapterInfo = (PIP_ADAPTER_INFO)buf.data();
    }
    if (GetAdaptersInfo(pAdapterInfo, &bufLen) == NO_ERROR) {
        for (PIP_ADAPTER_INFO p = pAdapterInfo; p != NULL; p = p->Next) {
            ULONG ip = inet_addr(p->IpAddressList.IpAddress.String);
            ULONG mask = inet_addr(p->IpAddressList.IpMask.String);
            if (ip != INADDR_NONE && ip != 0 && mask != INADDR_NONE && mask != 0) {
                ULONG bcast = (ip & mask) | (~mask);
                list.push_back({ ip, bcast });
            }
        }
    }
    return list;
}

void SendWakeOnLan(const std::wstring& macStr) {
    EnsureWinsock();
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

    auto ifaces = GetLanInterfaces();
    int ports[2] = { 9, 7 };

    // 1. Enviar por cada interfaz física a su broadcast de subred (ej. 192.168.1.255) y a 255.255.255.255
    for (const auto& iface : ifaces) {
        SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock == INVALID_SOCKET) continue;
        BOOL bcast = TRUE;
        setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (char*)&bcast, sizeof(bcast));

        sockaddr_in localAddr = {};
        localAddr.sin_family = AF_INET;
        localAddr.sin_addr.s_addr = iface.first;
        bind(sock, (sockaddr*)&localAddr, sizeof(localAddr));

        for (int port : ports) {
            sockaddr_in destSub = {};
            destSub.sin_family = AF_INET;
            destSub.sin_port = htons((u_short)port);
            destSub.sin_addr.s_addr = iface.second;
            sendto(sock, (char*)packet, sizeof(packet), 0, (sockaddr*)&destSub, sizeof(destSub));

            sockaddr_in destAll = {};
            destAll.sin_family = AF_INET;
            destAll.sin_port = htons((u_short)port);
            destAll.sin_addr.s_addr = INADDR_BROADCAST;
            sendto(sock, (char*)packet, sizeof(packet), 0, (sockaddr*)&destAll, sizeof(destAll));
        }
        closesocket(sock);
    }
}

void SendWakeOnLanAll() {
    for (const auto& mac : optTvMacs) {
        if (!mac.empty()) {
            for (int k = 0; k < 3; ++k) {
                SendWakeOnLan(mac);
                Sleep(40);
            }
        }
    }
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
static int ExtractSrvPortFromMdns(const unsigned char* pkt, int len) {
    for (int i = 12; i + 10 < len; ++i) {
        if (pkt[i] == 0x00 && pkt[i + 1] == 0x21 &&
            ((pkt[i + 2] == 0x00 || pkt[i + 2] == 0x80) && pkt[i + 3] == 0x01)) {
            int rdLen = (pkt[i + 8] << 8) | pkt[i + 9];
            if (rdLen >= 6 && i + 15 < len) {
                int port = (pkt[i + 14] << 8) | pkt[i + 15];
                if (port > 0 && port < 65536) return port;
            }
        }
    }
    return 7000;
}

static void SendAirPlayPhotoToIp(const std::string& tvIp, int port, const std::vector<char>& jpegBytes) {
    if (jpegBytes.empty()) return;
    EnsureWinsock();
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return;

    DWORD to = 3000;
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
            "X-Apple-Session-ID: 11111111-2222-3333-4444-555555555555\r\n"
            "X-Apple-AssetKey: F92F9B91-954E-4D63-BB9A-EEC771ADE6E8\r\n"
            "X-Apple-Transition: None\r\n"
            "Content-Length: " + std::to_string(jpegBytes.size()) + "\r\n\r\n";

        send(s, req.c_str(), (int)req.size(), 0);
        send(s, jpegBytes.data(), (int)jpegBytes.size(), 0);

        char resp[512] = {};
        recv(s, resp, sizeof(resp) - 1, 0);
        Sleep(20000);
    }
    closesocket(s);
}

static void DiscoverAndCastAirPlay() {
    EnsureWinsock();
    std::vector<char> jpegCopy;
    {
        std::lock_guard<std::mutex> lk(jpegMutex);
        jpegCopy = currentAlarmJpeg;
    }
    if (jpegCopy.empty()) return;

    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udp == INVALID_SOCKET) return;

    DWORD to = 2500;
    setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));

    sockaddr_in mcast = {};
    mcast.sin_family = AF_INET;
    mcast.sin_port = htons(5353);
    mcast.sin_addr.s_addr = inet_addr("224.0.0.251");

    const unsigned char mdnsQuery[] = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x08, '_','a','i','r','p','l','a','y',
        0x04, '_','t','c','p',
        0x05, 'l','o','c','a','l',
        0x00,
        0x00, 0x0C,
        0x00, 0x01
    };

    sendto(udp, (const char*)mdnsQuery, sizeof(mdnsQuery), 0, (sockaddr*)&mcast, sizeof(mcast));

    std::map<std::string, int> airplayTargets;
    unsigned char buf[2048];
    sockaddr_in sender = {};
    int senderLen = sizeof(sender);

    while (true) {
        int r = recvfrom(udp, (char*)buf, sizeof(buf), 0, (sockaddr*)&sender, &senderLen);
        if (r <= 0) break;
        std::string ip = inet_ntoa(sender.sin_addr);
        if (!ip.empty() && ip != "127.0.0.1") {
            int srvPort = ExtractSrvPortFromMdns(buf, r);
            if (airplayTargets.find(ip) == airplayTargets.end() || srvPort != 7000) {
                airplayTargets[ip] = srvPort;
            }
        }
    }
    closesocket(udp);

    for (const auto& kv : airplayTargets) {
        std::string ip = kv.first;
        int port = kv.second;
        std::thread([ip, port, jpegCopy]() {
            SendAirPlayPhotoToIp(ip, port, jpegCopy);
            if (port != 7000) SendAirPlayPhotoToIp(ip, 7000, jpegCopy);
        }).detach();
    }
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
    RenderAlarmToJpegBytes(alarmIndex, alertText);

    std::thread([]() {
        for (int attempt = 0; attempt < 3; ++attempt) {
            Sleep(attempt == 0 ? 1500 : 4500);
            DiscoverAndCastAirPlay();
        }
    }).detach();
}