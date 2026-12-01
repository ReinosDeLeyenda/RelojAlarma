#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "tv_cast.h"
#include "alarm_manager.h"
#include <thread>
#include <vector>
#include <mutex>
#include <string>
#include <cstdio>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
bool optTvEnabled = false;
std::wstring optTvName = L"", optTvPin = L"";
std::vector<std::wstring> optTvMacs;
static bool wsaInit = false;
static std::mutex apMtx;
static HANDLE hApProc = NULL, hApIn = NULL, hApOut = NULL;
static uint64_t cmdId = 1;
static std::string ToU8(const std::wstring& w) { if (w.empty()) return ""; int n = WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0); std::string s(n,0); WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,&s[0],n,0,0); if (!s.empty() && s.back()==0) s.pop_back(); return s; }
static std::string EscJ(const std::string& s) { std::string o; for (char c : s) { if (c=='"' || c=='\\') { o+='\\'; o+=c; } else if (c=='\n') o+="\\n"; else if (c!='\\r') o+=c; } return o; }
static std::wstring ExeAp() { wchar_t b[MAX_PATH]=L""; GetModuleFileNameW(0,b,MAX_PATH); std::wstring p(b); size_t i=p.find_last_of(L"\\/"); return ((i!=std::wstring::npos)?p.substr(0,i+1):L"")+L"open-airplay.exe"; }
void SendWakeOnLan(const std::wstring& mac) { if (!wsaInit) { WSADATA w; if (WSAStartup(MAKEWORD(2,2),&w)==0) wsaInit=true; } std::string cl; for (wchar_t c : mac) if ((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')||(c>=L'A'&&c<=L'F')) cl+=(char)c; if (cl.size()!=12) return; unsigned char pkt[102]; memset(pkt,0xFF,6); for (int i=0;i<6;++i) { unsigned int v=0; sscanf_s(cl.substr(i*2,2).c_str(),"%02x",&v); for (int k=1;k<=16;++k) pkt[k*6+i]=(unsigned char)v; } ULONG bl=15000; std::vector<BYTE> buf(bl); auto pA=(PIP_ADAPTER_INFO)buf.data(); if (GetAdaptersInfo(pA,&bl)==ERROR_BUFFER_OVERFLOW) { buf.resize(bl); pA=(PIP_ADAPTER_INFO)buf.data(); } if (GetAdaptersInfo(pA,&bl)==NO_ERROR) for (auto p=pA;p;p=p->Next) { ULONG ip=inet_addr(p->IpAddressList.IpAddress.String), mk=inet_addr(p->IpAddressList.IpMask.String); if (ip==INADDR_NONE||!ip||mk==INADDR_NONE||!mk) continue; SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP); if (s==INVALID_SOCKET) continue; BOOL bc=TRUE; setsockopt(s,SOL_SOCKET,SO_BROADCAST,(char*)&bc,sizeof(bc)); sockaddr_in la={AF_INET}; la.sin_addr.s_addr=ip; bind(s,(sockaddr*)&la,sizeof(la)); for (int pt : {9,7}) { sockaddr_in d={AF_INET,htons((u_short)pt)}; d.sin_addr.s_addr=(ip&mk)|(~mk); sendto(s,(char*)pkt,102,0,(sockaddr*)&d,sizeof(d)); d.sin_addr.s_addr=INADDR_BROADCAST; sendto(s,(char*)pkt,102,0,(sockaddr*)&d,sizeof(d)); } closesocket(s); } }
void SendWakeOnLanAll() { for (const auto& m : optTvMacs) if (!m.empty()) for (int k=0;k<3;++k) { SendWakeOnLan(m); Sleep(40); } }
static bool StartAp() { if (hApProc) { DWORD ec=0; if (GetExitCodeProcess(hApProc,&ec)&&ec==STILL_ACTIVE) return true; CloseHandle(hApProc); hApProc=0; if (hApIn){CloseHandle(hApIn);hApIn=0;} if (hApOut){CloseHandle(hApOut);hApOut=0;} } std::wstring ep=ExeAp(); if (GetFileAttributesW(ep.c_str())==INVALID_FILE_ATTRIBUTES) return false; SECURITY_ATTRIBUTES sa={sizeof(sa),0,TRUE}; HANDLE ir=0,iw=0,or_=0,ow=0; if (!CreatePipe(&or_,&ow,&sa,0)) return false; SetHandleInformation(or_,HANDLE_FLAG_INHERIT,0); if (!CreatePipe(&ir,&iw,&sa,0)) { CloseHandle(or_); CloseHandle(ow); return false; } SetHandleInformation(iw,HANDLE_FLAG_INHERIT,0); STARTUPINFOW si={sizeof(si)}; si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW; si.wShowWindow=SW_HIDE; si.hStdInput=ir; si.hStdOutput=ow; si.hStdError=ow; PROCESS_INFORMATION pi={}; std::wstring cl=L"\""+ep+L"\" -stdio"; std::vector<wchar_t> cb(cl.begin(),cl.end()); cb.push_back(0); BOOL ok=CreateProcessW(0,cb.data(),0,0,TRUE,CREATE_NO_WINDOW,0,0,&si,&pi); CloseHandle(ir); CloseHandle(ow); if (!ok) { CloseHandle(iw); CloseHandle(or_); return false; } CloseHandle(pi.hThread); hApProc=pi.hProcess; hApIn=iw; hApOut=or_; HANDLE rc=hApOut; std::thread([rc](){ char b[1024]; DWORD n=0; while (ReadFile(rc,b,1023,&n,0)&&n>0){} }).detach(); return true; }
static void SendCmd(const std::string& j) { std::lock_guard<std::mutex> lk(apMtx); if (!StartAp()||!hApIn) return; std::string p=j+"\n"; DWORD w=0; WriteFile(hApIn,p.c_str(),(DWORD)p.size(),&w,0); }
void TriggerTvAlarmCast(int, const std::wstring&) { if (!optTvEnabled) return; SendWakeOnLanAll(); std::wstring tw=optTvName, pw=optTvPin; std::thread([tw,pw](){ for (int a=0;a<2;++a) { Sleep(a==0?1500:5000); uint64_t id=0; { std::lock_guard<std::mutex> lk(apMtx); id=cmdId++; } std::string tu=EscJ(ToU8(tw)), pu=EscJ(ToU8(pw)); std::string c="{\"id\":"+std::to_string(id)+",\"cmd\":\"connect\""; if (!tu.empty()) c+=",\"target\":\""+tu+"\""; if (!pu.empty()) c+=",\"pin\":\""+pu+"\""; c+="}"; SendCmd(c); } }).detach(); }
void StopTvAlarmCast() { uint64_t id=0; { std::lock_guard<std::mutex> lk(apMtx); if (!hApProc) return; id=cmdId++; } SendCmd("{\"id\":"+std::to_string(id)+",\"cmd\":\"disconnect\"}"); }
