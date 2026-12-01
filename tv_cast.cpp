#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "tv_cast.h"
#include "dlna_cast.h"
#include <vector>
#include <string>
#include <map>
#include <thread>
#include <cstdio>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
bool optTvEnabled = false;
std::wstring optTvName = L"", optTvPin = L"";
std::vector<std::wstring> optTvMacs;
static bool wsaInit = false;
static void WolLog(const std::string& msg) {
  SYSTEMTIME st; GetLocalTime(&st);
  wchar_t ep[MAX_PATH]=L""; GetModuleFileNameW(0,ep,MAX_PATH); std::wstring p(ep);
  size_t i=p.find_last_of(L"\\/"); std::wstring lf=((i!=std::wstring::npos)?p.substr(0,i+1):L"")+L"tv_cast_debug.log";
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
void TriggerTvAlarmCast(int idx, const std::wstring& txt) { if (!optTvEnabled) return; WolLog("Alarma disparada -> Iniciando WOL (" + std::to_string(optTvMacs.size()) + " MACs) y DLNA Cast"); SendWakeOnLanAll(); StartDlnaCast(idx, txt, optTvName); }
void StopTvAlarmCast() { StopDlnaCast(); }
static std::string GetMacForIp(const std::string& ipStr) { ULONG dip=inet_addr(ipStr.c_str()); if (dip==INADDR_NONE||!dip) return ""; std::vector<ULONG> mac(2,0); ULONG len=6; if (SendARP(dip,0,mac.data(),&len)==NO_ERROR && len==6) { BYTE* b=(BYTE*)mac.data(); std::vector<char> buf(32,0); sprintf_s(buf.data(),32,"%02X:%02X:%02X:%02X:%02X:%02X",*(b+0),*(b+1),*(b+2),*(b+3),*(b+4),*(b+5)); return buf.data(); } return ""; }
std::vector<SmartTvDevice> DiscoverSmartTvs(int timeoutMs) { EnsureWsa(); std::map<std::string, SmartTvDevice> found; SOCKET mdns=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP); if (mdns!=INVALID_SOCKET) { DWORD to=(DWORD)timeoutMs; setsockopt(mdns,SOL_SOCKET,SO_RCVTIMEO,(char*)&to,sizeof(to)); sockaddr_in mc={AF_INET,htons(5353)}; mc.sin_addr.s_addr=inet_addr("224.0.0.251"); const unsigned char qGc[]={0,0,0,0,0,1,0,0,0,0,0,0,11,'_','g','o','o','g','l','e','c','a','s','t',4,'_','t','c','p',5,'l','o','c','a','l',0,0,12,0,1}; sendto(mdns,(const char*)qGc,sizeof(qGc),0,(sockaddr*)&mc,sizeof(mc)); std::vector<char> mbuf(2048,0); sockaddr_in src={}; int slen=sizeof(src); ULONGLONG t0=GetTickCount64(); while (GetTickCount64()-t0<(ULONGLONG)timeoutMs) { int r=recvfrom(mdns,mbuf.data(),2048,0,(sockaddr*)&src,&slen); if (r<=0) break; std::string ip=inet_ntoa(src.sin_addr); if (ip.empty()||ip=="127.0.0.1") continue; SmartTvDevice d; d.ip=U8ToW(ip); d.name=d.ip; d.tvType=L"Fire TV / AirScreen (DLNA)"; d.mac=U8ToW(GetMacForIp(ip)); found[ip]=d; } closesocket(mdns); } std::vector<SmartTvDevice> res; for (const auto& kv : found) res.push_back(kv.second); return res; }

