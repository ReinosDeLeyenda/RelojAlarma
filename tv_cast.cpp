#include "google_cast.h"
#include "dlna_cast.h"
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
void TriggerTvAlarmCast(int idx, const std::wstring& txt) { if (!optTvEnabled) return; StartDlnaCast(idx, txt, optTvName); StartGoogleCast(idx, txt, optTvName); SendWakeOnLanAll(); std::wstring tw=optTvName, pw=optTvPin; std::thread([tw,pw](){ for (int a=0;a<2;++a) { Sleep(a==0?1500:5000); uint64_t id=0; { std::lock_guard<std::mutex> lk(apMtx); id=cmdId++; } std::string tu=EscJ(ToU8(tw)), pu=EscJ(ToU8(pw)); std::string c="{\"id\":"+std::to_string(id)+",\"cmd\":\"connect\""; if (!tu.empty()) c+=",\"target\":\""+tu+"\""; if (!pu.empty()) c+=",\"pin\":\""+pu+"\""; c+="}"; SendCmd(c); } }).detach(); }
void StopTvAlarmCast() { StopDlnaCast(); StopGoogleCast(); uint64_t id=0; { std::lock_guard<std::mutex> lk(apMtx); if (!hApProc) return; id=cmdId++; } SendCmd("{\"id\":"+std::to_string(id)+",\"cmd\":\"disconnect\"}"); }
#include <winhttp.h>
#include <map>
#include <set>
#include <algorithm>
#pragma comment(lib, "winhttp.lib")

static std::wstring U8ToW(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, 0, 0);
    std::vector<wchar_t> w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n); return std::wstring(w.data());
}

static std::string ToLow(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return (char)tolower(c); });
    return s;
}

static std::string GetMacForIp(const std::string& ipStr) {
    ULONG destIp = inet_addr(ipStr.c_str());
    if (destIp == INADDR_NONE || destIp == 0) return "";
    ULONG macAddr[2] = {0}, phyLen = 6;
    if (SendARP(destIp, 0, macAddr, &phyLen) == NO_ERROR && phyLen == 6) {
        BYTE* b = (BYTE*)macAddr;
        char buf[2048];
        sprintf_s(buf, "%02X:%02X:%02X:%02X:%02X:%02X", b[0], b[1], b[2], b[3], b[4], b[5]);
        return buf;
    }
    return "";
}

static std::string ExtractXmlTag(const std::string& xml, const std::string& tag) {
    std::string openT = "<" + tag + ">", closeT = "</" + tag + ">";
    size_t p1 = xml.find(openT);
    if (p1 == std::string::npos) return "";
    p1 += openT.size();
    size_t p2 = xml.find(closeT, p1);
    if (p2 == std::string::npos) return "";
    return xml.substr(p1, p2 - p1);
}

static std::string FetchHttpUrl(const std::string& url) {
    std::wstring wUrl = U8ToW(url);
    URL_COMPONENTS uc = { sizeof(uc) };
    wchar_t host[256] = {}, path[1024] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 1023;
    if (!WinHttpCrackUrl(wUrl.c_str(), 0, 0, &uc)) return "";
    HINTERNET hSes = WinHttpOpen(L"SmartTvScanner/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, 0, 0, 0);
    if (!hSes) return "";
    WinHttpSetTimeouts(hSes, 800, 800, 800, 800);
    HINTERNET hCon = WinHttpConnect(hSes, host, uc.nPort, 0);
    std::string body;
    if (hCon) {
        HINTERNET hReq = WinHttpOpenRequest(hCon, L"GET", path, 0, 0, 0, 0);
        if (hReq) {
            if (WinHttpSendRequest(hReq, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(hReq, 0)) {
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                    std::vector<char> buf(avail + 1, 0);
                    DWORD read = 0;
                    if (WinHttpReadData(hReq, buf.data(), avail, &read) && read > 0) body.append(buf.data(), read);
                    if (body.size() > 32768) break;
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hCon);
    }
    WinHttpCloseHandle(hSes);
    return body;
}

static std::string ClassifyTvType(const std::string& text) {
    std::string low = ToLow(text);
    if (low.find("airplay") != std::string::npos || low.find("appletv") != std::string::npos || low.find("apple tv") != std::string::npos) return "Apple TV / AirPlay";
    if (low.find("webos") != std::string::npos || low.find("lg electronics") != std::string::npos || low.find("lge") != std::string::npos) return "LG webOS TV";
    if (low.find("samsung") != std::string::npos || low.find("tizen") != std::string::npos) return "Samsung Tizen TV";
    if (low.find("bravia") != std::string::npos || low.find("sony") != std::string::npos) return "Sony Bravia TV";
    if (low.find("googlecast") != std::string::npos || low.find("chromecast") != std::string::npos || low.find("android") != std::string::npos) return "Android TV / Chromecast";
    if (low.find("roku") != std::string::npos) return "Roku TV";
    if (low.find("philips") != std::string::npos) return "Philips Smart TV";
    if (low.find("hisense") != std::string::npos || low.find("vidaa") != std::string::npos) return "Hisense Smart TV";
    if (low.find("tcl") != std::string::npos) return "TCL Smart TV";
    if (low.find("panasonic") != std::string::npos || low.find("viera") != std::string::npos) return "Panasonic Viera TV";
    if (low.find("mediarenderer") != std::string::npos || low.find("tv") != std::string::npos || low.find("television") != std::string::npos) return "Smart TV (DLNA/UPnP)";
    return "";
}

std::vector<SmartTvDevice> DiscoverSmartTvs(int timeoutMs) {
    if (!wsaInit) { WSADATA w; if (WSAStartup(MAKEWORD(2,2),&w)==0) wsaInit=true; }
    std::map<std::string, SmartTvDevice> found;

    // 1. SSDP Discovery (239.255.255.250:1900)
    SOCKET ssdp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (ssdp != INVALID_SOCKET) {
        DWORD to = (DWORD)timeoutMs;
        setsockopt(ssdp, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
        sockaddr_in dst = { AF_INET, htons(1900) };
        dst.sin_addr.s_addr = inet_addr("239.255.255.250");
        const char* q = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ssdp:all\r\n\r\n";
        sendto(ssdp, q, (int)strlen(q), 0, (sockaddr*)&dst, sizeof(dst));

        std::set<std::string> visitedLocs;
        char buf[2048];
        sockaddr_in src = {}; int slen = sizeof(src);
        ULONGLONG t0 = GetTickCount64();
        while (GetTickCount64() - t0 < (ULONGLONG)timeoutMs) {
            int r = recvfrom(ssdp, buf, sizeof(buf) - 1, 0, (sockaddr*)&src, &slen);
            if (r <= 0) break;
            buf[r] = 0;
            std::string pkt(buf), ip = inet_ntoa(src.sin_addr);
            if (ip.empty() || ip == "127.0.0.1") continue;

            std::string loc;
            size_t lp = ToLow(pkt).find("location:");
            if (lp != std::string::npos) {
                size_t eol = pkt.find("\r\n", lp);
                loc = pkt.substr(lp + 9, (eol == std::string::npos ? pkt.size() : eol) - (lp + 9));
                while (!loc.empty() && (loc[0] == ' ' || loc[0] == '\t')) loc.erase(0, 1);
            }
            std::string info = pkt, friendly;
            if (!loc.empty() && visitedLocs.insert(loc).second) {
                std::string xml = FetchHttpUrl(loc);
                if (!xml.empty()) {
                    friendly = ExtractXmlTag(xml, "friendlyName");
                    info += " " + friendly + " " + ExtractXmlTag(xml, "manufacturer") + " " + ExtractXmlTag(xml, "modelName") + " " + ExtractXmlTag(xml, "deviceType");
                }
            }
            std::string tvType = ClassifyTvType(info);
            if (!tvType.empty()) {
                SmartTvDevice d;
                d.ip = U8ToW(ip);
                d.name = friendly.empty() ? d.ip : U8ToW(friendly);
                d.tvType = U8ToW(tvType);
                d.mac = U8ToW(GetMacForIp(ip));
                if (found.find(ip) == found.end() || friendly.size() > 0) found[ip] = d;
            }
        }
        closesocket(ssdp);
    }

    // 2. mDNS Discovery (_airplay._tcp.local y _googlecast._tcp.local)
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

        unsigned char mbuf[2048];
        sockaddr_in src = {}; int slen = sizeof(src);
        ULONGLONG t0 = GetTickCount64();
        while (GetTickCount64() - t0 < 1500) {
            int r = recvfrom(mdns, (char*)mbuf, sizeof(mbuf), 0, (sockaddr*)&src, &slen);
            if (r <= 0) break;
            std::string ip = inet_ntoa(src.sin_addr);
            if (ip.empty() || ip == "127.0.0.1") continue;
            std::string raw(reinterpret_cast<char*>(mbuf), r);
            bool isAp = (raw.find("_airplay") != std::string::npos);
            bool isGc = (raw.find("_googlecast") != std::string::npos);
            if (isAp || isGc) {
                std::string t = isAp ? "AirPlay / Apple TV" : "Chromecast / Google TV";
                if (found.find(ip) != found.end()) {
                    if (found[ip].tvType.find(L"AirPlay") == std::wstring::npos && isAp) found[ip].tvType += L" + AirPlay";
                } else {
                    SmartTvDevice d;
                    d.ip = U8ToW(ip);
                    d.name = d.ip;
                    d.tvType = U8ToW(t);
                    d.mac = U8ToW(GetMacForIp(ip));
                    found[ip] = d;
                }
            }
        }
        closesocket(mdns);
    }

    std::vector<SmartTvDevice> res;
    for (const auto& kv : found) res.push_back(kv.second);
    return res;
}






