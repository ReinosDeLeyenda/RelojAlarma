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
