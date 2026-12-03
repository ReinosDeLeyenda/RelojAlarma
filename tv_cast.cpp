#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "tv_cast.h"
extern bool g_tvWasOffBeforeAlarm;
extern bool optDebugLogs;
#include "dlna_cast.h"
#include "telegram_notify.h"
#include <vector>
#include <string>
#include <map>
#include <thread>
#include <cstdio>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
bool optTvEnabled = false;
bool optTvCastMaps = true;
bool optServerMode = false;
std::wstring optTvName = L"", optTvPin = L"";
int optTvMethod = 0;
std::vector<std::wstring> optTvMacs;
static bool wsaInit = false;
static void WolLog(const std::string& msg) {
  if (!optDebugLogs) return;
  SYSTEMTIME st; GetLocalTime(&st);
  wchar_t ep[MAX_PATH]=L""; GetModuleFileNameW(0,ep,MAX_PATH); std::wstring p(ep);
  size_t i=p.find_last_of(L"\\/"); std::wstring lf=((i!=std::wstring::npos)?p.substr(0,i+1):L"")+L"startup.log";
  FILE* fp=nullptr;
  if(_wfopen_s(&fp,lf.c_str(),L"a, ccs=UTF-8")==0 && fp){
    fwprintf(fp,L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] %S\n",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,st.wMilliseconds,msg.c_str());
    fclose(fp);
  }
}
static void EnsureWsa() { if (!wsaInit) { WSADATA w; if (WSAStartup(MAKEWORD(2,2),&w)==0) wsaInit=true; } }
static std::wstring U8ToW(const std::string& s) { if (s.empty()) return L""; int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0); std::vector<wchar_t> b(n,0); MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,b.data(),n); return std::wstring(b.data()); }
static bool BuildWolPkt(const std::wstring& mac, std::vector<unsigned char>& pkt) {
  std::string cl; for (wchar_t c : mac) if ((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')||(c>=L'A'&&c<=L'F')) cl+=(char)c;
  if (cl.size()!=12) return false; pkt.assign(102, 0xFF);
  for (int i=0;i<6;++i) { unsigned int v=0; sscanf_s(cl.substr(i*2,2).c_str(),"%02x",&v); for (int k=1;k<=16;++k) pkt.at(k*6+i)=(unsigned char)v; }
  return true;
}
void SendWakeOnLan(const std::wstring& mac) {
  EnsureWsa(); std::vector<unsigned char> pkt; if (!BuildWolPkt(mac, pkt)) return;
  ULONG bl=15000; std::vector<BYTE> buf(bl); auto pA=(PIP_ADAPTER_INFO)buf.data();
  if (GetAdaptersInfo(pA,&bl)==ERROR_BUFFER_OVERFLOW) { buf.resize(bl); pA=(PIP_ADAPTER_INFO)buf.data(); }
  if (GetAdaptersInfo(pA,&bl)==NO_ERROR) for (auto p=pA;p;p=p->Next) {
    ULONG ip=inet_addr(p->IpAddressList.IpAddress.String), mk=inet_addr(p->IpAddressList.IpMask.String);
    if (ip==INADDR_NONE||!ip||mk==INADDR_NONE||!mk) continue;
    SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP); if (s==INVALID_SOCKET) continue;
    BOOL bc=TRUE; setsockopt(s,SOL_SOCKET,SO_BROADCAST,(char*)&bc,sizeof(bc));
    sockaddr_in la={AF_INET}; la.sin_addr.s_addr=ip; bind(s,(sockaddr*)&la,sizeof(la));
    for (int pt : {9,7}) {
      sockaddr_in d={AF_INET,htons((u_short)pt)}; d.sin_addr.s_addr=(ip&mk)|(~mk); sendto(s,(char*)pkt.data(),102,0,(sockaddr*)&d,sizeof(d));
      d.sin_addr.s_addr=INADDR_BROADCAST; sendto(s,(char*)pkt.data(),102,0,(sockaddr*)&d,sizeof(d));
    } closesocket(s);
  }
}
void SendWakeOnLanAll() {
  if (optDebugLogs) { FILE* f=nullptr; wchar_t ep[MAX_PATH]=L""; GetModuleFileNameW(0,ep,MAX_PATH); std::wstring s(ep); size_t k=s.find_last_of(L"\\/"); s=(k!=std::wstring::npos)?s.substr(0,k+1):L""; if(_wfopen_s(&f,(s+L"startup.log").c_str(),L"a, ccs=UTF-8")==0 && f){ SYSTEMTIME st; GetLocalTime(&st); fwprintf(f,L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [WOL] Enviando paquetes Wake-on-LAN a las MACs configuradas...\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds); fclose(f);} }
  EnsureWsa(); std::vector<std::wstring> macs=optTvMacs; std::wstring ipW=optTvName;
  std::thread([macs, ipW]() {
    std::vector<char> ipB(64,0); WideCharToMultiByte(CP_UTF8,0,ipW.c_str(),-1,ipB.data(),63,0,0);
    for (int burst=0; burst<6; ++burst) {
      for (const auto& m : macs) {
        std::vector<unsigned char> pkt; if (!BuildWolPkt(m, pkt)) continue;
        SendWakeOnLan(m);
        if (ipB.at(0)!=0) { SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP); if (s!=INVALID_SOCKET) { for (int pt : {9,7,40000}) { sockaddr_in d={AF_INET,htons((u_short)pt)}; d.sin_addr.s_addr=inet_addr(ipB.data()); sendto(s,(char*)pkt.data(),102,0,(sockaddr*)&d,sizeof(d)); } closesocket(s); } }
      } Sleep(250);
    }
  }).detach();
}
void TriggerTvAlarmCast(int idx, const std::wstring& txt) { 
    if (!optTvEnabled && !optServerMode) return; 
    std::thread([txt]() { TelegramNotifyAlarm(txt, L"Alarma disparada en el reloj"); }).detach();
    WolLog("Alarma disparada -> Iniciando WOL (" + std::to_string(optTvMacs.size()) + " MACs) y DLNA Cast");
    // Recordar si la TV estaba apagada ANTES de encenderla
    g_tvWasOffBeforeAlarm = !TvIsOnByAdb(optTvName);
    WolLog(std::string("[TV] Estado previo: ") + (g_tvWasOffBeforeAlarm ? "APAGADA (se apagara tras 5 min)" : "ENCENDIDA"));
    SendWakeOnLanAll(); 
    StartDlnaCast(idx, txt, optTvName); 
}
void StopTvAlarmCast() { StopDlnaCast(); }

#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

static std::string LowTv(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}
static std::string HttpGetTv(const std::string& url) {
  std::wstring wu = U8ToW(url);
  URL_COMPONENTS uc = { sizeof(uc) };
  std::vector<wchar_t> h(256, 0), p(1024, 0);
  uc.lpszHostName = h.data(); uc.dwHostNameLength = 255;
  uc.lpszUrlPath = p.data(); uc.dwUrlPathLength = 1023;
  if (!WinHttpCrackUrl(wu.c_str(), 0, 0, &uc)) return "";
  HINTERNET s = WinHttpOpen(L"TvScan/1.0", 1, 0, 0, 0);
  if (!s) return "";
  WinHttpSetTimeouts(s, 700, 700, 700, 700);
  HINTERNET c = WinHttpConnect(s, h.data(), uc.nPort, 0);
  std::string out;
  if (c) {
    HINTERNET r = WinHttpOpenRequest(c, L"GET", p.data(), 0, 0, 0, 0);
    if (r && WinHttpSendRequest(r, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(r, 0)) {
      DWORD av = 0;
      while (WinHttpQueryDataAvailable(r, &av) && av > 0) {
        std::vector<char> bf(av + 1, 0); DWORD rd = 0;
        if (WinHttpReadData(r, bf.data(), av, &rd) && rd > 0) out.append(bf.data(), rd);
        if (out.size() > 32768) break;
      }
    }
    if (r) WinHttpCloseHandle(r);
    WinHttpCloseHandle(c);
  }
  WinHttpCloseHandle(s);
  return out;
}
static std::string ParseFriendlyName(const std::string& locUrl, const std::string& ip) {
  if (!locUrl.empty()) {
    std::string xml = HttpGetTv(locUrl);
    size_t p1 = xml.find("<friendlyName>");
    if (p1 != std::string::npos) {
      p1 += 14;
      size_t p2 = xml.find("</friendlyName>", p1);
      if (p2 != std::string::npos && p2 > p1) return xml.substr(p1, p2 - p1);
    }
  }
  std::string ej = HttpGetTv("http://" + ip + ":8008/setup/eureka_info");
  size_t np = ej.find("\"name\":\"");
  if (np != std::string::npos) {
    np += 8;
    size_t ne = ej.find("\"", np);
    if (ne != std::string::npos && ne > np) return ej.substr(np, ne - np);
  }
  return "";
}
static bool CheckTcpPort(const std::string& ip, int port, int ms) {
  SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == INVALID_SOCKET) return false;
  u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
  sockaddr_in a = { AF_INET, htons((u_short)port) };
  a.sin_addr.s_addr = inet_addr(ip.c_str());
  connect(s, (sockaddr*)&a, sizeof(a));
  fd_set wf; FD_ZERO(&wf); FD_SET(s, &wf);
  timeval tv = { ms / 1000, (ms % 1000) * 1000 };
  bool open = (select(0, 0, &wf, 0, &tv) > 0);
  closesocket(s);
  return open;
}
static std::string GetMacForIp(const std::string& ipStr) {
  ULONG dip = inet_addr(ipStr.c_str());
  if (dip == INADDR_NONE || !dip) return "";
  std::vector<ULONG> mac(2, 0); ULONG len = 6;
  if (SendARP(dip, 0, mac.data(), &len) == NO_ERROR && len == 6) {
    BYTE* b = (BYTE*)mac.data();
    std::vector<char> buf(32, 0);
    sprintf_s(buf.data(), 32, "%02X:%02X:%02X:%02X:%02X:%02X", *(b+0), *(b+1), *(b+2), *(b+3), *(b+4), *(b+5));
    return buf.data();
  }
  return "";
}
std::vector<SmartTvDevice> DiscoverSmartTvs(int timeoutMs) {
  EnsureWsa();
  struct DevInfo { std::string loc, name; bool dlna=false, airplay=false, gcast=false, miracast=false, dial=false; };
  std::map<std::string, DevInfo> devs;

  SOCKET ssdp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (ssdp != INVALID_SOCKET) {
    DWORD to = (DWORD)timeoutMs;
    setsockopt(ssdp, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
    sockaddr_in d = { AF_INET, htons(1900) };
    d.sin_addr.s_addr = inet_addr("239.255.255.250");
    const char* q = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ssdp:all\r\n\r\n";
    ULONG bl2=15000; std::vector<BYTE> bf2(bl2); auto pA2=(PIP_ADAPTER_INFO)bf2.data();
    if (GetAdaptersInfo(pA2,&bl2)==ERROR_BUFFER_OVERFLOW) { bf2.resize(bl2); pA2=(PIP_ADAPTER_INFO)bf2.data(); }
    if (GetAdaptersInfo(pA2,&bl2)==NO_ERROR) for (auto p=pA2;p;p=p->Next) {
      ULONG lip = inet_addr(p->IpAddressList.IpAddress.String);
      if (lip != INADDR_NONE && lip != 0) {
        setsockopt(ssdp, IPPROTO_IP, IP_MULTICAST_IF, (char*)&lip, sizeof(lip));
        ULONG bl2=15000; std::vector<BYTE> bf2(bl2); auto pA2=(PIP_ADAPTER_INFO)bf2.data();
    if (GetAdaptersInfo(pA2,&bl2)==ERROR_BUFFER_OVERFLOW) { bf2.resize(bl2); pA2=(PIP_ADAPTER_INFO)bf2.data(); }
    if (GetAdaptersInfo(pA2,&bl2)==NO_ERROR) for (auto p=pA2;p;p=p->Next) {
      ULONG lip = inet_addr(p->IpAddressList.IpAddress.String);
      if (lip != INADDR_NONE && lip != 0) {
        setsockopt(ssdp, IPPROTO_IP, IP_MULTICAST_IF, (char*)&lip, sizeof(lip));
        sendto(ssdp, q, (int)strlen(q), 0, (sockaddr*)&d, sizeof(d));
      }
    }
      }
    }
    std::vector<char> buf(2048, 0); sockaddr_in src = {}; int sl = sizeof(src);
    ULONGLONG t0 = GetTickCount64();
    while (GetTickCount64() - t0 < (ULONGLONG)timeoutMs) {
      int r = recvfrom(ssdp, buf.data(), 2047, 0, (sockaddr*)&src, &sl);
      if (r <= 0) break;
      std::string ip = inet_ntoa(src.sin_addr);
      if (ip.empty() || ip == "127.0.0.1") continue;
      std::string pkt(buf.data(), r), low = LowTv(pkt);
      bool isTv = false;
      if (low.find("avtransport") != std::string::npos || low.find("mediarenderer") != std::string::npos) { devs[ip].dlna = true; isTv = true; }
      if (low.find("dial-multiscreen") != std::string::npos) { devs[ip].dial = true; isTv = true; }
      if (low.find("miracast") != std::string::npos || low.find("microsoft.com:service:cast") != std::string::npos) { devs[ip].miracast = true; isTv = true; }
      if (isTv) {
        size_t lp = low.find("location:");
        if (lp != std::string::npos && devs[ip].loc.empty()) {
          size_t eol = pkt.find("\r\n", lp);
          std::string loc = pkt.substr(lp + 9, (eol == std::string::npos ? pkt.size() : eol) - (lp + 9));
          while (!loc.empty() && (loc.front() == ' ' || loc.front() == '\t')) loc.erase(0, 1);
          devs[ip].loc = loc;
        }
      } else if (devs.find(ip) == devs.end()) {
        devs.erase(ip);
      }
    }
    closesocket(ssdp);
  }

  SOCKET mdns = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (mdns != INVALID_SOCKET) {
    DWORD to = 1200;
    setsockopt(mdns, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
    sockaddr_in mc = { AF_INET, htons(5353) };
    mc.sin_addr.s_addr = inet_addr("224.0.0.251");
    const unsigned char qAp[] = { 0,0,0,0,0,1,0,0,0,0,0,0, 8,'_','a','i','r','p','l','a','y', 4,'_','t','c','p', 5,'l','o','c','a','l',0, 0,12, 0,1 };
    const unsigned char qGc[] = { 0,0,0,0,0,1,0,0,0,0,0,0, 11,'_','g','o','o','g','l','e','c','a','s','t', 4,'_','t','c','p', 5,'l','o','c','a','l',0, 0,12, 0,1 };
    sendto(mdns, (const char*)qAp, sizeof(qAp), 0, (sockaddr*)&mc, sizeof(mc));
    sendto(mdns, (const char*)qGc, sizeof(qGc), 0, (sockaddr*)&mc, sizeof(mc));
    std::vector<char> mbuf(2048, 0); sockaddr_in src = {}; int sl = sizeof(src);
    ULONGLONG t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 1400) {
      int r = recvfrom(mdns, mbuf.data(), 2047, 0, (sockaddr*)&src, &sl);
      if (r <= 0) break;
      std::string ip = inet_ntoa(src.sin_addr);
      if (ip.empty() || ip == "127.0.0.1") continue;
      std::string raw(mbuf.data(), r);
      if (raw.find("_airplay") != std::string::npos) devs[ip].airplay = true;
      if (raw.find("_googlecast") != std::string::npos) devs[ip].gcast = true;
    }
    closesocket(mdns);
  }

  std::vector<SmartTvDevice> res;
  for (auto& kv : devs) {
    const std::string& ip = kv.first;
    auto& info = kv.second;
    if (!info.airplay && CheckTcpPort(ip, 7000, 180)) info.airplay = true;
    if (!info.gcast && (CheckTcpPort(ip, 8008, 180) || CheckTcpPort(ip, 8009, 180))) info.gcast = true;
    if (!info.miracast && CheckTcpPort(ip, 7236, 180)) info.miracast = true;

    std::string fname = ParseFriendlyName(info.loc, ip);
    std::wstring protos;
    auto addP = [&](const wchar_t* p) { if (!protos.empty()) protos += L", "; protos += p; };
    if (info.dlna) addP(L"DLNA");
    if (info.airplay) addP(L"AirPlay");
    if (info.gcast) addP(L"Google Cast");
    if (info.miracast) addP(L"Miracast");
    if (info.dial) addP(L"DIAL/FireTV");
    if (protos.empty()) protos = L"SmartTV";

    SmartTvDevice d;
    d.ip = U8ToW(ip);
    d.name = fname.empty() ? d.ip : U8ToW(fname);
    d.tvType = protos;
    d.mac = U8ToW(GetMacForIp(ip));
    res.push_back(d);
  }
  return res;
}

void CastBitmapFileToTv(const std::wstring& p, const std::wstring& t) { if (!optTvEnabled || !optTvCastMaps) return; SendWakeOnLanAll(); CastCustomImageToTv(p, t, optTvName); }
