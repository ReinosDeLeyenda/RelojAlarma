#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include "updater.h"
#include <winhttp.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include "dlna_cast.h"
#include "tv_cast.h"
#include "alarm_manager.h"
#include <vector>
#include <string>
#include <thread>
#include <mutex>
#include <atomic>
#include <algorithm>
#include <fstream>
#include <cstdio>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
extern bool optDebugLogs;
extern int optHttpPort;
static std::vector<char> g_jpgBytes, g_mp4Bytes, g_mp3Bytes;
static std::mutex g_mtx, g_logMtx;
static bool g_srv = false; static std::string g_lastIp;
static std::atomic<int> g_castGen{0};
static std::wstring ExeDir() { wchar_t b[MAX_PATH]=L""; GetModuleFileNameW(0,b,MAX_PATH); std::wstring p(b); size_t i=p.find_last_of(L"\\/"); return (i!=std::wstring::npos)?p.substr(0,i+1):L""; }
static std::string ToU8(const std::wstring& w);
static void CastLog(const std::string& msg);

static std::wstring FindBinTool(const wchar_t* exeName) {
  std::wstring dir = ExeDir();
  CastLog("[ADBDBG] ExeDir = " + ToU8(dir));

  CastLog("[ADBDBG] Buscando herramienta");
  CastLog("[ADBDBG] ExeDir=" + ToU8(dir));

  std::wstring inBin = dir + L"bin\\" + exeName;
  CastLog("[ADBDBG] Probe bin=" + ToU8(inBin));

  DWORD a1 = GetFileAttributesW(inBin.c_str());
  CastLog(std::string("[ADBDBG] bin exists=") + ((a1 != INVALID_FILE_ATTRIBUTES) ? "YES" : "NO"));

  if (a1 != INVALID_FILE_ATTRIBUTES) {
    CastLog("[ADBDBG] Encontrado en bin");
    return inBin;
  }

  std::wstring inRoot = dir + exeName;
  CastLog("[ADBDBG] Probe root=" + ToU8(inRoot));

  DWORD a2 = GetFileAttributesW(inRoot.c_str());
  CastLog(std::string("[ADBDBG] root exists=") + ((a2 != INVALID_FILE_ATTRIBUTES) ? "YES" : "NO"));

  if (a2 != INVALID_FILE_ATTRIBUTES) {
    CastLog("[ADBDBG] Encontrado en root");
    return inRoot;
  }

  wchar_t pBuf[MAX_PATH] = L"";
  if (SearchPathW(NULL, exeName, NULL, MAX_PATH, pBuf, NULL) > 0) {
    CastLog("[ADBDBG] Encontrado en PATH=" + ToU8(pBuf));
    return pBuf;
  }

  CastLog("[ADBDBG] NO ENCONTRADO");
  return L"";
}
static std::string ToU8(const std::wstring& w) { if (w.empty()) return ""; int n=WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0); std::vector<char> b(n,0); WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,b.data(),n,0,0); return std::string(b.data()); }
static std::wstring ToW(const std::string& s) { if (s.empty()) return L""; int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0); std::vector<wchar_t> b(n,0); MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,b.data(),n); return std::wstring(b.data()); }
static std::string Low(std::string s) { for (auto& c : s) c=(char)tolower((unsigned char)c); return s; }
static void CastLog(const std::string& msg) { if (!optDebugLogs) return; std::lock_guard<std::mutex> lk(g_logMtx); SYSTEMTIME st; GetLocalTime(&st); std::vector<wchar_t> ts(64,0); swprintf(ts.data(),64,L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] ",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,st.wMilliseconds); FILE* fp=nullptr; if(_wfopen_s(&fp,(ExeDir()+L"startup.log").c_str(),L"a, ccs=UTF-8")==0 && fp){ fwprintf(fp,L"%s[v%s] %s\n",ts.data(), GetCurrentExeVersion().c_str(), ToW(msg).c_str()); fclose(fp); } }
static std::string LocalIp(const std::string& dst) { SOCKET s=socket(AF_INET,SOCK_DGRAM,0); sockaddr_in d={AF_INET,htons(5555)}; d.sin_addr.s_addr=inet_addr(dst.c_str()); if(connect(s,(sockaddr*)&d,sizeof(d))!=0){closesocket(s);return "";} sockaddr_in l={}; int ln=sizeof(l); getsockname(s,(sockaddr*)&l,&ln); closesocket(s); return inet_ntoa(l.sin_addr); }
static void SendBinHttp(SOCKET c, const std::string& req, const std::vector<char>& dat, const std::string& mime) {
  // Timeout de 5 segundos para send/recv (evita CLOSE_WAIT eterno)
  DWORD timeoutMs = 5000;
  setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeoutMs, sizeof(timeoutMs));
  setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeoutMs, sizeof(timeoutMs));
  if (dat.empty()) { CastLog("[HTTP] contenido vacio, respondo 404"); std::string e404 = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; send(c,e404.c_str(),(int)e404.size(),0); return; } std::string low = Low(req); bool isHead = (req.rfind("HEAD ",0)==0);
  size_t total=dat.size(), start=0, end=total-1; bool hasRange=false; size_t rp=low.find("range: bytes=");
  if(rp!=std::string::npos){ hasRange=true; rp+=13; size_t dash=low.find("-",rp); if(dash!=std::string::npos){ start=(size_t)_atoi64(low.substr(rp,dash-rp).c_str()); size_t eol=low.find("\r\n",dash); std::string es=low.substr(dash+1,(eol==std::string::npos?low.size():eol)-(dash+1)); if(!es.empty()) end=(size_t)_atoi64(es.c_str()); if(end>=total) end=total-1; } }
  if(start>=total) start=0; size_t len=(end>=start)?(end-start+1):0;
  std::string h = (hasRange ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n") + std::string("Content-Type: ") + mime + "\r\nAccept-Ranges: bytes\r\n";
  if(hasRange) h += "Content-Range: bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" + std::to_string(total) + "\r\n";
  h += "Content-Length: " + std::to_string(len) + "\r\nConnection: close\r\n\r\n";
  send(c,h.c_str(),(int)h.size(),0);

CastLog(
  "[HTTP] RANGE start=" +
  std::to_string(start) +
  " end=" +
  std::to_string(end) +
  " len=" +
  std::to_string(len)
);

if(!isHead && len>0)
{
  auto t0 = std::chrono::steady_clock::now();

  size_t totalSent = 0;

  while(totalSent < len)
  {
    int chunk = (int)std::min<size_t>(
      262144,
      len - totalSent
    );

    int sent = send(
      c,
      dat.data() + start + totalSent,
      chunk,
      0
    );

    if(sent <= 0)
    {
      break;
    }

    totalSent += (size_t)sent;
    CastLog("[HTTP] Enviados " + std::to_string(totalSent) + "/" + std::to_string(len) + " bytes");
  }
    shutdown(c, SD_SEND);

  auto ms =
    std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0
    ).count();

  CastLog(
    "[HTTP] COMPLETE totalSent=" +
    std::to_string(totalSent) +
    " expected=" +
    std::to_string(len) +
    " timeMs=" +
    std::to_string(ms)
  );
}
}
static void RunHttp() {
  if (g_srv) return; g_srv = true;
  std::thread([](){
    SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    int nodelay = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay)); int opt=1;
    setsockopt(s,SOL_SOCKET,SO_REUSEADDR,(char*)&opt,sizeof(opt));
    sockaddr_in a={AF_INET,htons(optHttpPort)}; a.sin_addr.s_addr=INADDR_ANY;
    CastLog("[HTTPDBG] RunHttp ENTER");

if(bind(s,(sockaddr*)&a,sizeof(a))!=0 || listen(s,16)!=0)
{
  CastLog("[HTTPDBG] bind/listen FAILED");
  return;
}

CastLog("[HTTPDBG] bind/listen OK");
CastLog("[HTTPDBG] antes del while");
    CastLog("[HTTPDBG] entrando while");
while(true){

  CastLog("[HTTPDBG] WAITING ACCEPT");
      CastLog("[HTTPDBG] esperando accept");

SOCKET c=accept(s,0,0);

CastLog(
  "[HTTPDBG] accept retorno=" +
  std::to_string((long long)c)
);

if(c==INVALID_SOCKET)
{
  CastLog("[HTTPDBG] INVALID_SOCKET");
  continue;
}
      std::thread([c](){
        std::vector<char> b(4096,0);

CastLog("[HTTP] conexion aceptada");

int r=recv(c,b.data(),4095,0);

CastLog(
    "[HTTP] recv=" +
    std::to_string(r)
);
        if(r>0){
          std::string req(b.data(),r);

CastLog("[HTTP] REQUEST BEGIN");
CastLog(req);
CastLog("[HTTP] REQUEST END");

CastLog("[HTTP] " + req.substr(0, req.find("\r\n")));
          std::vector<char> jpg, mp4, mp3;
          { std::lock_guard<std::mutex> lk(g_mtx); jpg=g_jpgBytes; mp4=g_mp4Bytes; mp3=g_mp3Bytes; }
          if(req.find("/alarm.mp3")!=std::string::npos){ CastLog("[HTTP] Sirviendo alarm.mp3 a TV"); SendBinHttp(c,req,mp3,"audio/mpeg"); } else if(req.find("/alarm.mp4")!=std::string::npos){ CastLog("[HTTP] Sirviendo alarm.mp4 a TV"); SendBinHttp(c,req,mp4,"video/mp4"); }
          else if(req.find("/alarm.jpg")!=std::string::npos){ SendBinHttp(c,req,jpg,"image/jpeg"); }
          else {
            CastLog("[HTTP] Sirviendo alarm.html a Amazon Silk");
            std::string mediaTag = "<div id=\"b\" tabindex=\"0\" onclick=\"go()\" style=\"position:fixed;inset:0;width:100vw;height:100vh;background:#000\">"
              "<img src=\"/alarm.jpg\" style=\"width:100%;height:100%;object-fit:contain\" />"
              "<audio id=\"a\" src=\"/alarm.mp3\" preload=\"auto\" loop></audio></div>"
              "<script>function go(){var a=document.getElementById('a');if(a){a.volume=1.0;a.play().catch(function(){});}}window.onload=function(){document.getElementById('b').focus();go();};document.addEventListener('keydown',go);document.addEventListener('touchstart',go);</script>";
            std::string html = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>html,body{margin:0;padding:0;width:100%;height:100%;background:#111;overflow:hidden}</style></head><body>" + mediaTag + "</body></html>";
            std::string h = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: " + std::to_string(html.size()) + "\r\nConnection: close\r\n\r\n";
            send(c,h.c_str(),(int)h.size(),0); send(c,html.c_str(),(int)html.size(),0);
          }
        } closesocket(c);
      }).detach();
    }
  }).detach();
}
static std::wstring g_alarmBanner;
static std::string RunAdb(const std::wstring& adb, const std::wstring& args, DWORD timeoutMs = 1800) {
    std::wstring cmd = L"\"" + adb + L"\" " + args;
    std::vector<wchar_t> cb(cmd.begin(), cmd.end()); cb.push_back(0);
    SECURITY_ATTRIBUTES sa = { sizeof(sa), 0, TRUE };
    HANDLE or_ = 0, ow = 0;
    if (!CreatePipe(&or_, &ow, &sa, 0)) return "";
    SetHandleInformation(or_, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE; si.hStdOutput = ow; si.hStdError = ow;
    PROCESS_INFORMATION pi = {};
    std::string out;
    
    if (CreateProcessW(0, cb.data(), 0, 0, TRUE, CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB, 0, 0, &si, &pi)) {
        CloseHandle(ow);
        DWORD startTime = GetTickCount();
        char buf[4096];
        DWORD dwRead;
        
        // Leer en tiempo real en lugar de esperar al proceso
        while (true) {
            DWORD waitRes = WaitForSingleObject(or_, 50); // Esperar máximo 50ms por datos
            if (waitRes == WAIT_OBJECT_0) {
                if (ReadFile(or_, buf, sizeof(buf), &dwRead, NULL) && dwRead > 0) {
                    out.append(buf, dwRead);
                } else {
                    break; // Fin del pipe (proceso cerrado)
                }
            }
            
            // Si el proceso ha terminado y no quedan datos, salir
            DWORD exitCode;
            if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode != STILL_ACTIVE) {
                // Leer lo que quede en el buffer
                while (PeekNamedPipe(or_, 0, 0, 0, &dwRead, 0) && dwRead > 0) {
                    if (ReadFile(or_, buf, sizeof(buf), &dwRead, NULL) && dwRead > 0) {
                        out.append(buf, dwRead);
                    }
                }
                break;
            }
            
            if (GetTickCount() - startTime > timeoutMs) {
                TerminateProcess(pi.hProcess, 1);
                break;
            }
        }
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    } else {
        CloseHandle(ow);
    }
    CloseHandle(or_);
    
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
}
static std::atomic<int> g_adbWarn{0};   // 0 = ok, 1 = sin autorizar, 2 = ADB no responde
int GetAdbWarnState() { return g_adbWarn.load(); }
static void UpdateAdbState(const std::wstring& adb, const std::wstring& wIp, const std::string& cRes) {
  std::string devs = RunAdb(adb, L"devices", 4000);
  std::string key = ToU8(wIp) + ":5555";
  int st = -1;
  size_t p = devs.find(key);
  if (p != std::string::npos) {
    size_t e = devs.find('\n', p);
    std::string line = devs.substr(p, e == std::string::npos ? std::string::npos : e - p);
    if (line.find("unauthorized") != std::string::npos) st = 1;
    else if (line.find("offline") != std::string::npos) st = 2;
    else st = 0;
  } else if (cRes.find("cannot connect") != std::string::npos || cRes.find("10061") != std::string::npos || cRes.find("failed to connect") != std::string::npos) {
    st = 2;
  }
  if (st >= 0) {
    if (st != g_adbWarn.load()) CastLog(st == 1 ? "[ADB] AVISO: TV sin autorizar" : (st == 2 ? "[ADB] AVISO: ADB no responde en la TV" : "[ADB] TV autorizada"));
    g_adbWarn = st;
  }
}
void CheckAdbAuthAsync() {
  if ((!optTvEnabled && !optServerMode) || optTvName.empty()) return;
  if (!(optTvMethod == 0 || optTvMethod == 1 || optTvMethod == 3)) return;
  std::wstring tv = optTvName;
  std::thread([tv]() {
    std::wstring adb = FindBinTool(L"adb.exe"); if (adb.empty()) return;
    RunAdb(adb, L"start-server", 10000);
    std::string c = RunAdb(adb, L"connect " + tv + L":5555", 6000);
    UpdateAdbState(adb, tv, c);
  }).detach();
}
static void EncodeMp4AndLoad(const std::wstring& jpgPath, const std::wstring& sndPath) {
  std::wstring dir = ExeDir();
  CastLog("[ADBDBG] ExeDir = " + ToU8(dir)); std::wstring mp4Path = dir + L"alarm_cast.mp4"; DeleteFileW(mp4Path.c_str());
  std::wstring ffFound = FindBinTool(L"ffmpeg.exe"); std::wstring ffExe = ffFound.empty() ? L"ffmpeg.exe" : ffFound;
  std::wstring cmd = L"\"" + ffExe + L"\" -y -loop 1 -framerate 2 -i \"" + jpgPath + L"\" ";
  if (!sndPath.empty() && GetFileAttributesW(sndPath.c_str())!=INVALID_FILE_ATTRIBUTES) cmd += L"-stream_loop -1 -i \"" + sndPath + L"\" ";
  else cmd += L"-f lavfi -i \"sine=frequency=880:beep_factor=4:duration=60\" ";
  cmd += L"-c:v libx264 -preset ultrafast -tune stillimage -pix_fmt yuv420p -c:a aac -ac 2 -ar 48000 -b:a 128k -t 55 -movflags +faststart \"" + mp4Path + L"\"";
  STARTUPINFOW si={sizeof(si)}; si.dwFlags=STARTF_USESHOWWINDOW; si.wShowWindow=SW_HIDE;
  PROCESS_INFORMATION pi={}; std::vector<wchar_t> cb(cmd.begin(),cmd.end()); cb.push_back(0);
  if(CreateProcessW(0,cb.data(),0,0,FALSE,CREATE_NO_WINDOW,0,0,&si,&pi)){ WaitForSingleObject(pi.hProcess,20000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
  std::wstring mp3Path = dir + L"alarm_cast.mp3"; DeleteFileW(mp3Path.c_str());
  std::wstring cmd3 = L"\"" + ffExe + L"\" -y " + (!sndPath.empty() && GetFileAttributesW(sndPath.c_str())!=INVALID_FILE_ATTRIBUTES ? (L"-stream_loop -1 -i \"" + sndPath + L"\"") : L"-f lavfi -i \"sine=frequency=880:beep_factor=4:duration=60\"") + L" -c:a libmp3lame -b:a 128k -t 55 \"" + mp3Path + L"\"";
  std::vector<wchar_t> cb3(cmd3.begin(),cmd3.end()); cb3.push_back(0);
  if(CreateProcessW(0,cb3.data(),0,0,FALSE,CREATE_NO_WINDOW,0,0,&si,&pi)){ WaitForSingleObject(pi.hProcess,15000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
  std::vector<char> jb, mb, m3b;
  { std::ifstream f3(mp3Path, std::ios::binary); if(f3) m3b.assign((std::istreambuf_iterator<char>(f3)), std::istreambuf_iterator<char>()); }
  { std::ifstream f1(jpgPath, std::ios::binary); if(f1) jb.assign((std::istreambuf_iterator<char>(f1)), std::istreambuf_iterator<char>()); }
  { std::ifstream f2(mp4Path, std::ios::binary); if(f2) mb.assign((std::istreambuf_iterator<char>(f2)), std::istreambuf_iterator<char>()); }
  std::lock_guard<std::mutex> lk(g_mtx); g_jpgBytes = std::move(jb); g_mp4Bytes = std::move(mb); g_mp3Bytes = std::move(m3b);
}

static void HttpGetVoid(const std::string& url, std::string& out) {
  std::wstring wu = ToW(url); URL_COMPONENTS uc = { sizeof(uc) };
  std::vector<wchar_t> h(256, 0), p(1024, 0);
  uc.lpszHostName = h.data(); uc.dwHostNameLength = 255; uc.lpszUrlPath = p.data(); uc.dwUrlPathLength = 1023;
  if (!WinHttpCrackUrl(wu.c_str(), 0, 0, &uc)) return;
  HINTERNET s = WinHttpOpen(L"DLNA/1.0", 1, 0, 0, 0); if (!s) return;
  WinHttpSetTimeouts(s, 1200, 1200, 1200, 1200);
  HINTERNET c = WinHttpConnect(s, h.data(), uc.nPort, 0);
  if (c) {
    HINTERNET r = WinHttpOpenRequest(c, L"GET", p.data(), 0, 0, 0, 0);
    if (r && WinHttpSendRequest(r, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(r, 0)) {
      DWORD av = 0; while (WinHttpQueryDataAvailable(r, &av) && av > 0) {
        std::vector<char> bf(av + 1, 0); DWORD rd = 0;
        if (WinHttpReadData(r, bf.data(), av, &rd) && rd > 0) out.append(bf.data(), rd);
      }
    } if (r) WinHttpCloseHandle(r); WinHttpCloseHandle(c);
  } WinHttpCloseHandle(s);
}
static void SoapPost(const std::string& url, const std::string& act, const std::string& xml) {
  std::wstring wu = ToW(url); URL_COMPONENTS uc = { sizeof(uc) };
  std::vector<wchar_t> h(256, 0), p(1024, 0);
  uc.lpszHostName = h.data(); uc.dwHostNameLength = 255; uc.lpszUrlPath = p.data(); uc.dwUrlPathLength = 1023;
  if (!WinHttpCrackUrl(wu.c_str(), 0, 0, &uc)) return;
  HINTERNET s = WinHttpOpen(L"DLNA/1.0", 1, 0, 0, 0); if (!s) return;
  HINTERNET c = WinHttpConnect(s, h.data(), uc.nPort, 0);
  if (c) {
    HINTERNET r = WinHttpOpenRequest(c, L"POST", p.data(), 0, 0, 0, 0);
    if (r) {
      std::wstring hd = L"Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPACTION: \"urn:schemas-upnp-org:service:AVTransport:1#" + ToW(act) + L"\"\r\n";
      WinHttpSendRequest(r, hd.c_str(), (DWORD)hd.size(), (LPVOID)xml.c_str(), (DWORD)xml.size(), (DWORD)xml.size(), 0);
      WinHttpReceiveResponse(r, 0); WinHttpCloseHandle(r);
    } WinHttpCloseHandle(c);
  } WinHttpCloseHandle(s);
}
static std::string g_dlnaCtrlUrl;
static std::string g_cachedCtrl, g_cachedCtrlIp;
static void SendToTvByMethod(const std::string& tvIp, int gen) {
  std::string my = LocalIp(tvIp); if (my.empty()) return;
  
  // Detección: si el ADB no responde o el usuario ya sabe que es Samsung/LG,
  // forzar el método DLNA (2) en lugar de ADB (0, 1 o 3).
  std::wstring adb = FindBinTool(L"adb.exe");
  bool hasAdb = !adb.empty();
  
  if (hasAdb && !g_tvIsNonAndroid) {
      // Intentar conectar una vez para ver si es Android
      std::wstring wIp = ToW(tvIp);
      std::string cRes = RunAdb(adb, L"connect " + wIp + L":5555", 3000);
      if (cRes.find("connected") == std::string::npos) {
          // Si falla, es probable que no sea Android (Samsung/LG)
          g_tvIsNonAndroid = true;
          CastLog("[TV] No se pudo conectar por ADB. Cambiando a modo DLNA (Samsung/LG).");
      }
  }
  
  int m = optTvMethod;
  // Si sabemos que no es Android, forzar DLNA puro
  if (g_tvIsNonAndroid) {
      m = 2;
      CastLog("[TV] Forzando método DLNA para TV no-Android.");
  }
  std::string my = LocalIp(tvIp); if (my.empty()) return;
  std::wstring adb = FindBinTool(L"adb.exe");
  bool hasAdb = !adb.empty();
  
  if (m == 3) {
    if (!hasAdb) return;
    std::wstring wIp = ToW(tvIp); g_lastIp = tvIp;
    RunAdb(adb, L"start-server", 10000); std::string cRes = RunAdb(adb, L"connect " + wIp + L":5555", 6000);
    if (cRes.find("connected") == std::string::npos) { RunAdb(adb, L"kill-server"); RunAdb(adb, L"start-server", 10000); cRes = RunAdb(adb, L"connect " + wIp + L":5555", 6000); }
    CastLog("[ADB] connect -> " + cRes); UpdateAdbState(adb, wIp, cRes);
    RunAdb(adb, L"-s " + wIp + L":5555 shell input keyevent KEYCODE_WAKEUP");
    std::wstring u = L"http://" + ToW(my) + L":" + std::to_wstring(optHttpPort) + L"/alarm.mp4?t=" + std::to_wstring(gen);
    std::wstring cmd = L"-s " + wIp + L":5555 shell am start -n com.amazon.cloud9/.browsing.BrowserActivity -a android.intent.action.VIEW -d \"" + u + L"\" -t \"video/mp4\"";
    std::string r = RunAdb(adb, cmd);
    CastLog("[SILK] Abriendo video en Silk -> " + ToU8(u) + " | " + r);
    Sleep(2000);
    RunAdb(adb, L"-s " + wIp + L":5555 shell input keyevent 126"); // KEYCODE_MEDIA_PLAY
    Sleep(200);
    RunAdb(adb, L"-s " + wIp + L":5555 shell input keyevent 126");
    CastLog("[SILK MP4] Abriendo video directo en TV -> " + ToU8(u) + " | " + r);
    std::thread([adb, wIp, my, gen]() {
      while (g_castGen.load() == gen) {
        for (int w = 0; w < 55 && g_castGen.load() == gen; ++w) Sleep(1000);
        if (g_castGen.load() != gen) break;
        std::wstring uLoop = L"http://" + ToW(my) + L":" + std::to_wstring(optHttpPort) + L"/alarm.mp4?t=" + std::to_wstring(gen) + L"&r=" + std::to_wstring(GetTickCount64());
        RunAdb(adb, L"-s " + wIp + L":5555 shell am start -n com.amazon.cloud9/.browsing.BrowserActivity -a android.intent.action.VIEW -d \"" + uLoop + L"\" -t \"video/mp4\"");
            Sleep(2000);
            RunAdb(adb, L"-s " + wIp + L":5555 shell input keyevent 126");
      }
    }).detach();
    return;
  }
  if ((m == 0 || m == 1) && hasAdb) {
    std::wstring wIp = ToW(tvIp); g_lastIp = tvIp;
    RunAdb(adb, L"start-server", 10000); std::string cRes = RunAdb(adb, L"connect " + wIp + L":5555", 6000);
    if (cRes.find("connected") == std::string::npos) { RunAdb(adb, L"kill-server"); RunAdb(adb, L"start-server", 10000); cRes = RunAdb(adb, L"connect " + wIp + L":5555", 6000); }
    CastLog("[ADB] connect -> " + cRes); UpdateAdbState(adb, wIp, cRes);
    RunAdb(adb, L"-s " + wIp + L":5555 shell input keyevent KEYCODE_WAKEUP");
    // Abrir AirScreen con monkey (más fiable que am start)
    CastLog("[ADB] Abriendo AirScreen con monkey...");
    std::string lRes = RunAdb(adb, L"-s " + wIp + L":5555 shell monkey -p com.ionitech.airscreen 1", 2000);
    CastLog("[ADB] AirScreen launch: " + lRes);
    Sleep(800);
  }
  std::string mu = "http://" + my + ":" + std::to_string(optHttpPort) + "/alarm.mp4";  CastLog("[DLNA] Buscando receptor AVTransport en " + tvIp + " (metodo=" + std::to_string(m) + ")");
  for (int tryN = 0; tryN < 6 && g_castGen.load() == gen; ++tryN) {
    if (tryN > 0) Sleep(2500);
    SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (u == INVALID_SOCKET) continue;
    DWORD to = 4500; setsockopt(u, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
    sockaddr_in la = { AF_INET }; la.sin_addr.s_addr = inet_addr(my.c_str()); bind(u, (sockaddr*)&la, sizeof(la));
    std::string q = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: urn:schemas-upnp-org:service:AVTransport:1\r\n\r\n";
    ULONG mcIf = inet_addr(my.c_str());
    setsockopt(u, IPPROTO_IP, IP_MULTICAST_IF, (char*)&mcIf, sizeof(mcIf));
    sockaddr_in d = { AF_INET, htons(1900) }; d.sin_addr.s_addr = inet_addr("239.255.255.250");
    sendto(u, q.c_str(), (int)q.size(), 0, (sockaddr*)&d, sizeof(d));
    d.sin_addr.s_addr = inet_addr(tvIp.c_str());
    sendto(u, q.c_str(), (int)q.size(), 0, (sockaddr*)&d, sizeof(d));
    std::vector<char> b(2048, 0); sockaddr_in sr = {}; int sl = sizeof(sr); bool ok = false;
    int r = 0; while ((r = recvfrom(u, b.data(), 2047, 0, (sockaddr*)&sr, &sl)) > 0) {
      std::string pkt(b.data(), r), ip = inet_ntoa(sr.sin_addr); if (ip != tvIp) continue;
      size_t lp = Low(pkt).find("location:"); if (lp == std::string::npos) continue;
      size_t eol = pkt.find("\r\n", lp); std::string loc = pkt.substr(lp + 9, (eol == std::string::npos ? pkt.size() : eol) - (lp + 9));
      while (!loc.empty() && (loc.front() == ' ' || loc.front() == '\t')) loc.erase(0, 1);
      std::string xml; HttpGetVoid(loc, xml);
      size_t sp = xml.find("AVTransport:1"); if (sp == std::string::npos) continue;
      size_t cp = xml.find("<controlURL>", sp); if (cp == std::string::npos) continue; cp += 12;
      size_t ce = xml.find("</controlURL>", cp); if (ce == std::string::npos) continue;
      std::string path = xml.substr(cp, ce - cp);
      size_t p1 = loc.find("://"), p2 = loc.find("/", p1 + 3);
      std::string ctrl = (path.find("http") == 0) ? path : (loc.substr(0, p2) + (path.front() == '/' ? path : "/" + path));
      g_dlnaCtrlUrl = ctrl; g_cachedCtrl = ctrl; g_cachedCtrlIp = tvIp;
      std::string didl = "&lt;DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" xmlns:dc=\"http://purl.org\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\"&gt;&lt;item id=\"0\" parentID=\"-1\" restricted=\"1\"&gt;&lt;dc:title&gt;Alarma&lt;/dc:title&gt;&lt;upnp:class&gt;object.item.videoItem&lt;/upnp:class&gt;&lt;res protocolInfo=\"http-get:*:video/mp4:DLNA.ORG_OP=01;DLNA.ORG_FLAGS=01700000000000000000000000000000\"&gt;" + mu + "&lt;/res&gt;&lt;/item&gt;&lt;/DIDL-Lite&gt;";
      std::string body = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><CurrentURI>" + mu + "</CurrentURI><CurrentURIMetaData>" + didl + "</CurrentURIMetaData></u:SetAVTransportURI></s:Body></s:Envelope>";
      std::string play = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><Speed>1</Speed></u:Play></s:Body></s:Envelope>";
      CastLog("[DLNA] Enviando video+audio -> " + mu);
      SoapPost(ctrl, "SetAVTransportURI", body); Sleep(150); SoapPost(ctrl, "Play", play); ok = true; break;
    } closesocket(u); if (ok) break; CastLog("[DLNA] Intento " + std::to_string(tryN + 1) + " sin respuesta SSDP de " + tvIp);
  }
}
void StartDlnaCast(int idx, const std::wstring& txt, const std::wstring& tgt) { g_alarmBanner = (idx >= 0 && idx < (int)alarms.size() && alarms.at(idx).type == 1) ? txt : std::wstring();
  int gen = ++g_castGen; CastLog("=== [BUILD v2.5 - LEANBACK DEBUGHTTP 20261202-A] Nueva ejecucion (metodo=" + std::to_string(optTvMethod) + ") ==="); RunHttp(); std::string tf = ToU8(tgt); if(tf.empty()) return;
  std::thread([idx, txt, tf, gen]() {
    std::wstring dir = ExeDir();
  CastLog("[ADBDBG] ExeDir = " + ToU8(dir)); std::wstring jpgPath = dir + L"alarm_frame.jpg";
    Gdiplus::Bitmap bmp(1920,1080,PixelFormat24bppRGB); Gdiplus::Graphics g(&bmp);
    Gdiplus::SolidBrush bg(Gdiplus::Color(255,150,15,15)); g.FillRectangle(&bg,0,0,1920,1080);
    Gdiplus::Pen pen(Gdiplus::Color(255,255,220,80),8.0f); g.DrawRectangle(&pen,30,30,1860,1020);
    Gdiplus::FontFamily ff(L"Segoe UI"); Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter); sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::SolidBrush wh(Gdiplus::Color(255,255,255,255)); Gdiplus::SolidBrush yl(Gdiplus::Color(255,255,245,100));
    bool hasG = (idx>=0 && idx<(int)alarms.size() && !alarms.at(idx).medGroups.empty());
    if(!hasG){
      Gdiplus::Font fn(&ff,86,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
      Gdiplus::RectF r(60,60,1800,960); g.DrawString(txt.c_str(),-1,&fn,r,&sf,&wh);
    } else {
      Gdiplus::Font fn(&ff,62,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
      Gdiplus::RectF r(60,45,1800,250); g.DrawString(txt.c_str(),-1,&fn,r,&sf,&wh);
      const auto& gs=alarms.at(idx).medGroups; int cnt=(int)gs.size(), gap=28;
      int cw=(1800-gap*(cnt-1))/cnt, ty=320, by=1020;
      Gdiplus::Font gf(&ff,42,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
      Gdiplus::SolidBrush cb(Gdiplus::Color(255,120,12,12));
      for(int i=0;i<cnt;++i){
        int cx=60+i*(cw+gap); g.FillRectangle(&cb,cx,ty,cw,by-ty); g.DrawRectangle(&pen,cx,ty,cw,by-ty);
        Gdiplus::RectF rn((float)cx+10,(float)ty+10,(float)cw-20,60); g.DrawString(gs.at(i).name.c_str(),-1,&gf,rn,&sf,&yl);
        int pc=(int)gs.at(i).photos.size(); if(pc>0){
          int sh=((by-ty-90)-15*(pc-1))/pc;
          for(int p=0;p<pc;++p){
            std::wstring rl=gs.at(i).photos.at(p); std::wstring fp=(rl.find(L':')!=std::wstring::npos)?rl:(dir+rl);
            Gdiplus::Image im(fp.c_str());
            if(im.GetLastStatus()==Gdiplus::Ok && im.GetWidth()>0){
              int rw=cw-30, rh=(std::max)(40,sh);
              double sc=(std::min)((double)rw/im.GetWidth(),(double)rh/im.GetHeight());
              int dw=(int)(im.GetWidth()*sc), dh=(int)(im.GetHeight()*sc);
              g.DrawImage(&im,cx+15+(rw-dw)/2,ty+80+p*(sh+15)+(rh-dh)/2,dw,dh);
            }
          }
        }
      }
    }
    UINT num=0,sz=0; Gdiplus::GetImageEncodersSize(&num,&sz); std::vector<BYTE> bf(sz);
    auto* inf=(Gdiplus::ImageCodecInfo*)bf.data(); Gdiplus::GetImageEncoders(num,sz,inf);
    CLSID cl={}; for(UINT i=0;i<num;++i) if(!wcscmp(inf[i].MimeType,L"image/jpeg")) cl=inf[i].Clsid;
    bmp.Save(jpgPath.c_str(), &cl, 0);
    std::wstring snd = (idx>=0 && idx<(int)alarms.size() && alarms.at(idx).soundMode==2) ? alarms.at(idx).soundPath : L"";
    EncodeMp4AndLoad(jpgPath, snd);
    if(g_castGen.load()==gen) SendToTvByMethod(tf, gen);
  }).detach();
}
void CastCustomImageToTv(const std::wstring& imgPath, const std::wstring&, const std::wstring& tgt) {
  int gen = ++g_castGen; CastLog("=== [BUILD v2.5 - LEANBACK DEBUGHTTP 20261202-A] Nueva ejecucion (metodo=" + std::to_string(optTvMethod) + ") ==="); RunHttp(); std::string tf = ToU8(tgt); if(tf.empty()) return;
  std::wstring banner = g_alarmBanner; std::thread([imgPath, tf, gen, banner]() {
    std::wstring dir = ExeDir();
  CastLog("[ADBDBG] ExeDir = " + ToU8(dir)); std::wstring jpgPath = dir + L"alarm_frame.jpg";
    Gdiplus::Bitmap bmp(1920,1080,PixelFormat24bppRGB); Gdiplus::Graphics g(&bmp);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    Gdiplus::SolidBrush bg(Gdiplus::Color(255,18,22,30)); g.FillRectangle(&bg,0,0,1920,1080);
    const int bannerH = banner.empty() ? 0 : 200;
    if (bannerH > 0) {
      Gdiplus::SolidBrush bb(Gdiplus::Color(255,150,15,15)); g.FillRectangle(&bb,0,0,1920,bannerH);
      Gdiplus::Pen bp(Gdiplus::Color(255,255,220,80),6.0f); g.DrawRectangle(&bp,3,3,1914,bannerH-6);
      Gdiplus::FontFamily bff(L"Segoe UI"); Gdiplus::StringFormat bsf;
      bsf.SetAlignment(Gdiplus::StringAlignmentCenter); bsf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
      Gdiplus::Font bfn(&bff,54,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
      Gdiplus::SolidBrush bwh(Gdiplus::Color(255,255,255,255));
      Gdiplus::RectF brc(30,10,1860,(float)bannerH-20); g.DrawString(banner.c_str(),-1,&bfn,brc,&bsf,&bwh);
    }
    Gdiplus::Image src(imgPath.c_str());
    if(src.GetLastStatus()==Gdiplus::Ok && src.GetWidth()>0){
      int areaH = 1080 - bannerH; double sc=(std::min)(1920.0/src.GetWidth(),(double)areaH/src.GetHeight());
      int dw=(int)(src.GetWidth()*sc), dh=(int)(src.GetHeight()*sc);
      g.DrawImage(&src,(1920-dw)/2,bannerH+(areaH-dh)/2,dw,dh);
    }
    UINT num=0,sz=0; Gdiplus::GetImageEncodersSize(&num,&sz); std::vector<BYTE> bf(sz);
    auto* inf=(Gdiplus::ImageCodecInfo*)bf.data(); Gdiplus::GetImageEncoders(num,sz,inf);
    CLSID cl={}; for(UINT i=0;i<num;++i) if(!wcscmp(inf[i].MimeType,L"image/jpeg")) cl=inf[i].Clsid;
    bmp.Save(jpgPath.c_str(), &cl, 0);
    EncodeMp4AndLoad(jpgPath, L"");
    if(g_castGen.load()==gen) SendToTvByMethod(tf, gen);
  }).detach();
}

void TvStandbyByAdb(const std::wstring& tvIp)
{
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) { CastLog("[ADB] adb.exe NO ENCONTRADO para Standby"); return; }
    CastLog("[ADB] TV Standby -> " + ToU8(tvIp));
    RunAdb(adb, L"connect " + tvIp + L":5555", 6000);
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent 223", 5000);
}
void StopDlnaCast() { g_alarmBanner.clear();
  ++g_castGen;
  if (!g_dlnaCtrlUrl.empty()) {
    std::string st = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:Stop xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID></u:Stop></s:Body></s:Envelope>";
    SoapPost(g_dlnaCtrlUrl, "Stop", st);
    g_dlnaCtrlUrl.clear();
  }
  std::string ip = g_lastIp; g_lastIp.clear(); if(ip.empty()) return;
  std::wstring adb = FindBinTool(L"adb.exe"); if(adb.empty()) return;
  std::wstring wIp = ToW(ip);
  if (optTvMethod == 3) {
    RunAdb(adb, L"-s " + wIp + L":5555 shell am force-stop com.amazon.cloud9");
  }
  // Volver a la entrada de television (TDT) dejando AirScreen activo en segundo plano
  RunAdb(adb, L"-s " + wIp + L":5555 shell input keyevent 170");
}

// ---------- Estado / Volumen / Canales de la TV (ADB) ----------
bool TvIsOnByAdb(const std::wstring& tvIp)
{
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return false;
    
    // 1. Intentar conectar. Si falla, la TV está apagada o ADB desactivado.
    std::string cRes = RunAdb(adb, L"connect " + tvIp + L":5555", 4000);
    if (cRes.find("connected") == std::string::npos) {
        // Si no dice "connected", consideramos que no está accesible
        return false;
    }

    // 2. Consultar el estado de energía. Timeout más corto.
    std::string st = RunAdb(adb, L"-s " + tvIp + L":5555 shell dumpsys power", 3000);
    
    // 3. Si no hay respuesta, la TV está en standby profundo o ADB se cayó
    if (st.empty()) return false;

    // 4. Comprobar explícitamente si está despierta
    bool isAwake = false;
    if (st.find("mWakefulness=Awake") != std::string::npos) isAwake = true;
    else if (st.find("Display Power: state=ON") != std::string::npos) isAwake = true;
    
    // Si encontramos Asleep, Doze, Dreaming u OFF, está apagada/standby
    if (st.find("mWakefulness=Asleep") != std::string::npos) isAwake = false;
    else if (st.find("mWakefulness=Doze") != std::string::npos) isAwake = false;
    else if (st.find("mWakefulness=Dreaming") != std::string::npos) isAwake = false;
    else if (st.find("Display Power: state=OFF") != std::string::npos) isAwake = false;
    else if (st.find("state=DOZE") != std::string::npos) isAwake = false;

    // Si no encontramos ninguna pista clara, asumimos apagada (más seguro)
    return isAwake;
}

void TvVolumeUpByAdb(const std::wstring& tvIp)
{
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return;
    RunAdb(adb, L"connect " + tvIp + L":5555", 4000);
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent 24", 3000);
}

void TvVolumeDownByAdb(const std::wstring& tvIp)
{
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return;
    RunAdb(adb, L"connect " + tvIp + L":5555", 4000);
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent 25", 3000);
}

void TvChannelUpByAdb(const std::wstring& tvIp)
{
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return;
    RunAdb(adb, L"connect " + tvIp + L":5555", 4000);
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent 166", 3000);
}

void TvChannelDownByAdb(const std::wstring& tvIp)
{
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return;
    RunAdb(adb, L"connect " + tvIp + L":5555", 4000);
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent 167", 3000);
}
