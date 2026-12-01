#include <atomic>
#include <algorithm>
#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <winhttp.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include "dlna_cast.h"
#include "alarm_manager.h"
#include <vector>
#include <string>
#include <thread>
#include <mutex>
#include <set>
#include <fstream>
#include <cstdio>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
static std::vector<char> g_mediaBytes; static std::string g_mediaMime = "image/jpeg";
static std::string g_mediaExt = "alarm.jpg"; static std::mutex g_mtx;
static bool g_srv = false; static std::string g_ctrl;
static std::string g_lastAdbIp; static std::atomic<bool> g_castActive{false};
static std::atomic<int> g_castGen{0};
static std::wstring ExeDir();
static std::wstring ToW(const std::string& s);
static std::wstring ExeDir();
static std::wstring ToW(const std::string& s);
static std::mutex g_logMtx;
static void CastLog(const std::string& msg) {
  std::lock_guard<std::mutex> lk(g_logMtx);
  SYSTEMTIME st; GetLocalTime(&st);
  wchar_t ts[64] = {};
  swprintf(ts, 64, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
  std::wstring logPath = ExeDir() + L"tv_cast_debug.log";
  FILE* fp = nullptr;
  if (_wfopen_s(&fp, logPath.c_str(), L"a, ccs=UTF-8") == 0 && fp) {
    fwprintf(fp, L"%s%s\n", ts, ToW(msg).c_str());
    fclose(fp);
  }
}
static void CheckCastRequirements(const std::string& targetIp, const std::string& localIp) {
  std::wstring dir = ExeDir();
  bool hasAdb = (GetFileAttributesW((dir + L"adb.exe").c_str()) != INVALID_FILE_ATTRIBUTES);
  CastLog(hasAdb ? "=== INICIO DIAGNOSTICO CAST [MODO ADB NATIVO] ===" : "=== INICIO DIAGNOSTICO CAST [MODO DLNA / UPnP] ===");
  CastLog("IP Destino TV: " + (targetIp.empty() ? std::string("(Auto SSDP)") : targetIp) + " | IP Local PC: " + (localIp.empty() ? std::string("NO DETECTADA") : localIp));
  bool hasLocalFf = (GetFileAttributesW((dir + L"ffmpeg.exe").c_str()) != INVALID_FILE_ATTRIBUTES);
  wchar_t pathFf[MAX_PATH] = L"";
  bool hasPathFf = (SearchPathW(NULL, L"ffmpeg.exe", NULL, MAX_PATH, pathFf, NULL) > 0);
  if (hasLocalFf || hasPathFf) CastLog("[REQ OK] ffmpeg.exe encontrado -> Generara video MP4 con audio.");
  else CastLog("[REQ AVISO] ffmpeg.exe NO encontrado -> Se enviara imagen estatica sin audio.");
  if (hasAdb) CastLog("[REQ OK] adb.exe encontrado -> Proyeccion directa nativa en Fire OS / Android TV sin apps de terceros.");
  else CastLog("[REQ INFO] adb.exe no presente -> Se usara descubrimiento DLNA / UPnP en red local.");
  CastLog("[REQ INFO] Puerto HTTP local: 18923 (permitido en Firewall de Windows).");
}
static std::wstring ExeDir() { wchar_t b[MAX_PATH]=L""; GetModuleFileNameW(0,b,MAX_PATH); std::wstring p(b); size_t i=p.find_last_of(L"\\/"); return (i!=std::wstring::npos)?p.substr(0,i+1):L""; }
static std::string ToU8(const std::wstring& w) { if (w.empty()) return ""; int n=WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0); std::vector<char> b(n,0); WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,b.data(),n,0,0); return std::string(b.data()); }
static std::wstring ToW(const std::string& s) { if (s.empty()) return L""; int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0); std::vector<wchar_t> b(n,0); MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,b.data(),n); return std::wstring(b.data()); }
static std::string Low(std::string s) { for (auto& c : s) c=(char)tolower((unsigned char)c); return s; }
static std::string LocalIp(const std::string& dst) { SOCKET s=socket(AF_INET,SOCK_DGRAM,0); sockaddr_in d={AF_INET,htons(1900)}; d.sin_addr.s_addr=inet_addr(dst.c_str()); if(connect(s,(sockaddr*)&d,sizeof(d))!=0){closesocket(s);return "";} sockaddr_in l={}; int ln=sizeof(l); getsockname(s,(sockaddr*)&l,&ln); closesocket(s); return inet_ntoa(l.sin_addr); }
static void RunHttp() {
  if (g_srv) return; g_srv = true;
  std::thread([](){
    SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP); int opt=1; setsockopt(s,SOL_SOCKET,SO_REUSEADDR,(char*)&opt,sizeof(opt));
    sockaddr_in a={AF_INET,htons(18923)}; a.sin_addr.s_addr=INADDR_ANY;
    if(bind(s,(sockaddr*)&a,sizeof(a))!=0 || listen(s,16)!=0) return;
    while(true){
      SOCKET c=accept(s,0,0); if(c==INVALID_SOCKET) continue;
      std::thread([c](){
        std::vector<char> b(4096,0); int r=recv(c,b.data(),4095,0);
        if(r>0){
          std::string req(b.data(),r), low=Low(req);
          bool isHead = (req.rfind("HEAD ",0)==0);
          std::vector<char> dat; std::string mime;
          { std::lock_guard<std::mutex> lk(g_mtx); dat=g_mediaBytes; mime=g_mediaMime; }
          if(!dat.empty()){
            size_t total=dat.size(), start=0, end=total-1;
            bool hasRange=false;
            size_t rp=low.find("range: bytes=");
            if(rp!=std::string::npos){
              hasRange=true; rp+=13;
              size_t dash=low.find("-",rp);
              if(dash!=std::string::npos){
                start=(size_t)_atoi64(low.substr(rp,dash-rp).c_str());
                size_t eol=low.find("\r\n",dash);
                std::string endStr=low.substr(dash+1,(eol==std::string::npos?low.size():eol)-(dash+1));
                if(!endStr.empty()) end=(size_t)_atoi64(endStr.c_str());
                if(end>=total) end=total-1;
              }
            }
            if(start>=total) start=0;
            size_t len=(end>=start)?(end-start+1):0;
            std::string h = hasRange ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
            h += "Content-Type: " + mime + "\r\n";
            h += "Accept-Ranges: bytes\r\n";
            h += "transferMode.dlna.org: Streaming\r\n";
            h += "contentFeatures.dlna.org: DLNA.ORG_OP=01;DLNA.ORG_CI=0;DLNA.ORG_FLAGS=01700000000000000000000000000000\r\n";
            if(hasRange) h += "Content-Range: bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" + std::to_string(total) + "\r\n";
            h += "Content-Length: " + std::to_string(len) + "\r\nConnection: close\r\n\r\n";
            send(c,h.c_str(),(int)h.size(),0);
            CastLog("HTTP " + std::string(isHead ? "HEAD" : "GET") + " -> Respuesta " + std::string(hasRange ? "206" : "200") + " (" + std::to_string(len) + "/" + std::to_string(total) + " bytes, " + mime + ")"); if(!isHead && len>0) send(c,dat.data()+start,(int)len,0);
          }
        }
        closesocket(c);
      }).detach();
    }
  }).detach();
}
static void BuildMediaPayload(int idx, const std::wstring& txt) {
  std::wstring dir = ExeDir(); std::wstring jpgPath = dir + L"alarm_frame.jpg";
  const int W=1920, H=1080;
  Gdiplus::Bitmap bmp(W,H,PixelFormat24bppRGB); Gdiplus::Graphics g(&bmp);
  g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  Gdiplus::SolidBrush bg(Gdiplus::Color(255,150,15,15)); g.FillRectangle(&bg,0,0,W,H);
  Gdiplus::Pen pen(Gdiplus::Color(255,255,220,80),8.0f); g.DrawRectangle(&pen,30,30,W-60,H-60);
  Gdiplus::FontFamily ff(L"Segoe UI"); Gdiplus::StringFormat sf;
  sf.SetAlignment(Gdiplus::StringAlignmentCenter); sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  Gdiplus::SolidBrush wh(Gdiplus::Color(255,255,255,255));
  Gdiplus::SolidBrush yl(Gdiplus::Color(255,255,245,100));
  bool hasG = (idx>=0 && idx<(int)alarms.size() && !alarms.at(idx).medGroups.empty());
  if (!hasG) {
    Gdiplus::Font fn(&ff,86,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
    Gdiplus::RectF r(60,60,W-120,H-120); g.DrawString(txt.c_str(),-1,&fn,r,&sf,&wh);
  } else {
    Gdiplus::Font fn(&ff,62,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
    Gdiplus::RectF r(60,45,W-120,250); g.DrawString(txt.c_str(),-1,&fn,r,&sf,&wh);
    const auto& gs = alarms.at(idx).medGroups; int cnt=(int)gs.size(), gap=28;
    int cw=(W-120-gap*(cnt-1))/cnt, ty=320, by=H-60;
    Gdiplus::Font gf(&ff,42,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
    Gdiplus::SolidBrush cb(Gdiplus::Color(255,120,12,12));
    for(int i=0;i<cnt;++i){
      int cx=60+i*(cw+gap); g.FillRectangle(&cb,cx,ty,cw,by-ty); g.DrawRectangle(&pen,cx,ty,cw,by-ty);
      Gdiplus::RectF rn((float)cx+10,(float)ty+10,(float)cw-20,60);
      g.DrawString(gs.at(i).name.c_str(),-1,&gf,rn,&sf,&yl);
      int pc=(int)gs.at(i).photos.size(); if(pc>0){
        int sh=((by-ty-90)-15*(pc-1))/pc;
        for(int p=0;p<pc;++p){
          std::wstring rl=gs.at(i).photos.at(p);
          std::wstring fp=(rl.find(L':')!=std::wstring::npos)?rl:(dir+rl);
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
  std::wstring mp4Path = dir + L"alarm_cast.mp4"; DeleteFileW(mp4Path.c_str());
  std::wstring sndPath = (idx>=0 && idx<(int)alarms.size() && alarms.at(idx).soundMode==2) ? alarms.at(idx).soundPath : L"";
  std::wstring ffExe = (GetFileAttributesW((dir+L"ffmpeg.exe").c_str())!=INVALID_FILE_ATTRIBUTES) ? (dir+L"ffmpeg.exe") : L"ffmpeg.exe";
  std::wstring cmd = L"\"" + ffExe + L"\" -y -loop 1 -framerate 2 -i \"" + jpgPath + L"\" ";
  if (!sndPath.empty() && GetFileAttributesW(sndPath.c_str())!=INVALID_FILE_ATTRIBUTES)
    cmd += L"-stream_loop -1 -i \"" + sndPath + L"\" ";
  else
    cmd += L"-f lavfi -i \"sine=frequency=880:beep_factor=4:duration=60\" ";
  cmd += L"-c:v libx264 -preset ultrafast -tune stillimage -pix_fmt yuv420p ";
  cmd += L"-c:a aac -b:a 128k -t 55 -movflags +faststart \"" + mp4Path + L"\"";
  STARTUPINFOW si={sizeof(si)}; si.dwFlags=STARTF_USESHOWWINDOW; si.wShowWindow=SW_HIDE;
  PROCESS_INFORMATION pi={}; std::vector<wchar_t> cb(cmd.begin(),cmd.end()); cb.push_back(0);
  if (CreateProcessW(0,cb.data(),0,0,FALSE,CREATE_NO_WINDOW,0,0,&si,&pi)) {
    WaitForSingleObject(pi.hProcess, 6000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
  }
  std::wstring chosen = jpgPath; std::string mime = "image/jpeg"; std::string ext = "alarm.jpg";
  if (GetFileAttributesW(mp4Path.c_str()) != INVALID_FILE_ATTRIBUTES) {
    chosen = mp4Path; mime = "video/mp4"; ext = "alarm.mp4";
  } else if (!sndPath.empty() && GetFileAttributesW(sndPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
    chosen = sndPath; mime = "audio/mpeg"; ext = "alarm.mp3";
  }
  std::ifstream ifs(chosen, std::ios::binary);
  if (ifs.is_open()) {
    std::vector<char> buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    size_t bSz = buf.size();
    std::lock_guard<std::mutex> lk(g_mtx); g_mediaBytes = std::move(buf); g_mediaMime = mime; g_mediaExt = ext;
    CastLog("Medio generado: " + ext + " (" + mime + ", " + std::to_string(bSz) + " bytes)");
  }
}
static std::string HttpGet(const std::string& url) {
  std::wstring wu=ToW(url); URL_COMPONENTS uc={sizeof(uc)};
  std::vector<wchar_t> h(256,0),p(1024,0);
  uc.lpszHostName=h.data(); uc.dwHostNameLength=255; uc.lpszUrlPath=p.data(); uc.dwUrlPathLength=1023;
  if(!WinHttpCrackUrl(wu.c_str(),0,0,&uc)) return "";
  HINTERNET s=WinHttpOpen(L"DLNA/1.0",1,0,0,0); if(!s) return "";
  WinHttpSetTimeouts(s,1200,1200,1200,1200);
  HINTERNET c=WinHttpConnect(s,h.data(),uc.nPort,0); std::string out;
  if(c){ HINTERNET r=WinHttpOpenRequest(c,L"GET",p.data(),0,0,0,0);
    if(r && WinHttpSendRequest(r,0,0,0,0,0,0) && WinHttpReceiveResponse(r,0)){
      DWORD av=0; while(WinHttpQueryDataAvailable(r,&av) && av>0){
        std::vector<char> bf(av+1,0); DWORD rd=0;
        if(WinHttpReadData(r,bf.data(),av,&rd) && rd>0) out.append(bf.data(),rd);
      }
    } if(r) WinHttpCloseHandle(r); WinHttpCloseHandle(c);
  } WinHttpCloseHandle(s); return out;
}
static void Soap(const std::string& url, const std::string& act, const std::string& xml) {
  std::wstring wu=ToW(url); URL_COMPONENTS uc={sizeof(uc)};
  std::vector<wchar_t> h(256,0),p(1024,0);
  uc.lpszHostName=h.data(); uc.dwHostNameLength=255; uc.lpszUrlPath=p.data(); uc.dwUrlPathLength=1023;
  if(!WinHttpCrackUrl(wu.c_str(),0,0,&uc)) return;
  HINTERNET s=WinHttpOpen(L"DLNA/1.0",1,0,0,0); if(!s) return;
  HINTERNET c=WinHttpConnect(s,h.data(),uc.nPort,0);
  if(c){ HINTERNET r=WinHttpOpenRequest(c,L"POST",p.data(),0,0,0,0);
    if(r){ std::wstring hd=L"Content-Type: text/xml; charset=\"utf-8\"\r\n";
      hd+=L"SOAPACTION: \"urn:schemas-upnp-org:service:AVTransport:1#"+ToW(act)+L"\"\r\n";
      WinHttpSendRequest(r,hd.c_str(),(DWORD)hd.size(),(LPVOID)xml.c_str(),(DWORD)xml.size(),(DWORD)xml.size(),0);
      WinHttpReceiveResponse(r,0); WinHttpCloseHandle(r);
    } WinHttpCloseHandle(c);
  } WinHttpCloseHandle(s);
}
static std::string RunAdbCapture(const std::wstring& adbExe, const std::wstring& args) {
  std::wstring cmd = L"\"" + adbExe + L"\" " + args;
  std::vector<wchar_t> cb(cmd.begin(), cmd.end()); cb.push_back(0);
  SECURITY_ATTRIBUTES sa = { sizeof(sa), 0, TRUE };
  HANDLE or_ = 0, ow = 0;
  if (!CreatePipe(&or_, &ow, &sa, 0)) return "";
  SetHandleInformation(or_, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si = { sizeof(si) };
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE; si.hStdOutput = ow; si.hStdError = ow;
  PROCESS_INFORMATION pi = {};
  std::string out;
  if (CreateProcessW(0, cb.data(), 0, 0, TRUE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) {
    CloseHandle(ow);
    if (WaitForSingleObject(pi.hProcess, 1800) == WAIT_TIMEOUT) {
      TerminateProcess(pi.hProcess, 1);
    }
    DWORD avail = 0;
    if (PeekNamedPipe(or_, 0, 0, 0, &avail, 0) && avail > 0) {
      std::vector<char> buf(avail + 1, 0); DWORD n = 0;
      if (ReadFile(or_, buf.data(), avail, &n, 0) && n > 0) out.append(buf.data(), n);
    }
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
  } else {
    CloseHandle(ow);
  }
  CloseHandle(or_);
  while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
  return out;
}

static void FocusAirScreenOnTv(const std::string& ip, const std::string& mediaUrl) {
  (void)mediaUrl;
  std::wstring dir = ExeDir();
  std::wstring adbExe = (GetFileAttributesW((dir + L"adb.exe").c_str()) != INVALID_FILE_ATTRIBUTES) ? (dir + L"adb.exe") : L"";
  if (adbExe.empty()) {
    wchar_t pBuf[MAX_PATH] = L"";
    if (SearchPathW(NULL, L"adb.exe", NULL, MAX_PATH, pBuf, NULL) > 0) adbExe = pBuf;
  }
  if (!adbExe.empty()) {
    std::wstring wIp = ToW(ip);
    g_lastAdbIp = ip;
    std::string cRes = RunAdbCapture(adbExe, L"connect " + wIp + L":5555");
    CastLog("[ADB] connect -> " + cRes);
    RunAdbCapture(adbExe, L"-s " + wIp + L":5555 shell input keyevent KEYCODE_WAKEUP");
    std::string pkgs = RunAdbCapture(adbExe, L"-s " + wIp + L":5555 shell pm list packages airscreen");
    std::string pkg = "com.ionitech.airscreen";
    size_t pp = pkgs.find("package:");
    if (pp != std::string::npos) {
      pp += 8;
      size_t pe = pkgs.find_first_of("\r\n ", pp);
      pkg = pkgs.substr(pp, (pe == std::string::npos ? pkgs.size() : pe) - pp);
    }
    std::string mRes = RunAdbCapture(adbExe, L"-s " + wIp + L":5555 shell monkey -p " + ToW(pkg) + L" -c android.intent.category.LAUNCHER 1");
    CastLog("[ADB] AirScreen al frente (" + pkg + ")");
    Sleep(900);
  }
}
static std::string GetCtrlUrl(const std::string& loc, const std::string& xml) {
  size_t sp=xml.find("AVTransport:1"); if(sp==std::string::npos) return "";
  size_t cp=xml.find("<controlURL>",sp); if(cp==std::string::npos) return ""; cp+=12;
  size_t ce=xml.find("</controlURL>",cp); if(ce==std::string::npos) return "";
  std::string path=xml.substr(cp,ce-cp);
  if(path.find("http")==0) return path;
  size_t p1=loc.find("://"); if(p1==std::string::npos) return "";
  size_t p2=loc.find("/",p1+3); std::string base=(p2==std::string::npos)?loc:loc.substr(0,p2);
  if(path.empty() || path.front()!='/') path="/"+path;
  return base+path;
}
void StartDlnaCast(int idx, const std::wstring& txt, const std::wstring& tgt) {
  int myGen = ++g_castGen;
  g_castActive.store(true);
  RunHttp();
  std::string tf = ToU8(tgt);

  std::thread([idx, txt, tf, myGen]() {
    BuildMediaPayload(idx, txt);
    if (g_castGen.load() != myGen) return;

    std::string mime, ext;
    { std::lock_guard<std::mutex> lk(g_mtx); mime = g_mediaMime; ext = g_mediaExt; }

    std::string my = tf.empty() ? "" : LocalIp(tf);
    CheckCastRequirements(tf, my);
    if (my.empty()) {
      CastLog("[ERROR] No se pudo obtener IP local para llegar a " + tf);
      return;
    }

    std::string mu = "http://" + my + ":18923/" + ext;
    std::wstring dir = ExeDir();
    std::wstring adb = dir + L"adb.exe";
    bool hasAdb = (GetFileAttributesW(adb.c_str()) != INVALID_FILE_ATTRIBUTES);

    // 1. Si hay ADB, despertar TV y poner AirScreen en primer plano encima de TDT/HDMI
    if (hasAdb && !tf.empty()) {
      std::wstring wIp = ToW(tf);
      g_lastAdbIp = tf;
      std::string cRes = RunAdbCapture(adb, L"connect " + wIp + L":5555");
      if (cRes.find("connected") == std::string::npos) { RunAdbCapture(adb, L"kill-server"); cRes = RunAdbCapture(adb, L"connect " + wIp + L":5555"); }
      CastLog("[ADB] connect -> " + cRes);
      RunAdbCapture(adb, L"-s " + wIp + L":5555 shell input keyevent KEYCODE_WAKEUP");
      RunAdbCapture(adb, L"-s " + wIp + L":5555 shell monkey -p com.ionitech.airscreen -c android.intent.category.LAUNCHER 1");
      Sleep(900);
    }
    // 2. VIA DLNA / UPnP (Smart TVs sin ADB)
    std::string uCls = (mime == "video/mp4") ? "object.item.videoItem" : "object.item.imageItem.photo";
    for (int tryN = 0; tryN < 8 && g_castGen.load() == myGen; ++tryN) {
      if (tryN > 0) Sleep(3000);
      SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
      if (u == INVALID_SOCKET) continue;
      DWORD to = 2000; setsockopt(u, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
      sockaddr_in la = { AF_INET }; la.sin_addr.s_addr = inet_addr(my.c_str());
      bind(u, (sockaddr*)&la, sizeof(la));

      std::string q = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: urn:schemas-upnp-org:service:AVTransport:1\r\n\r\n";
      sockaddr_in d = { AF_INET, htons(1900) }; d.sin_addr.s_addr = inet_addr("239.255.255.250");
      sendto(u, q.c_str(), (int)q.size(), 0, (sockaddr*)&d, sizeof(d));
      if (!tf.empty()) { d.sin_addr.s_addr = inet_addr(tf.c_str()); sendto(u, q.c_str(), (int)q.size(), 0, (sockaddr*)&d, sizeof(d)); }

      std::set<std::string> seen; std::vector<char> b(2048, 0); sockaddr_in sr = {}; int sl = sizeof(sr);
      bool ok = false; ULONGLONG t0 = GetTickCount64();
      while (GetTickCount64() - t0 < 2200) {
        int r = recvfrom(u, b.data(), 2047, 0, (sockaddr*)&sr, &sl); if (r <= 0) break;
        std::string pkt(b.data(), r), ip = inet_ntoa(sr.sin_addr);
        if (!tf.empty() && ip != tf) continue;
        size_t lp = Low(pkt).find("location:"); if (lp == std::string::npos) continue;
        size_t eol = pkt.find("\r\n", lp); std::string loc = pkt.substr(lp + 9, (eol == std::string::npos ? pkt.size() : eol) - (lp + 9));
        while (!loc.empty() && (loc.front() == ' ' || loc.front() == '\t')) loc.erase(0, 1);
        if (!seen.insert(loc).second) continue;
        std::string xml = HttpGet(loc), ctrl = GetCtrlUrl(loc, xml); if (ctrl.empty()) continue;

        CastLog("SSDP OK -> controlURL: " + ctrl);
        std::string didl = "&lt;DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" xmlns:dc=\"http://purl.org\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\"&gt;&lt;item id=\"0\" parentID=\"-1\" restricted=\"1\"&gt;&lt;dc:title&gt;Alarma&lt;/dc:title&gt;&lt;upnp:class&gt;" + uCls + "&lt;/upnp:class&gt;&lt;res protocolInfo=\"http-get:*:" + mime + ":DLNA.ORG_OP=01;DLNA.ORG_FLAGS=01700000000000000000000000000000\"&gt;" + mu + "&lt;/res&gt;&lt;/item&gt;&lt;/DIDL-Lite&gt;";
        std::string body = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><CurrentURI>" + mu + "</CurrentURI><CurrentURIMetaData>" + didl + "</CurrentURIMetaData></u:SetAVTransportURI></s:Body></s:Envelope>";
        std::string play = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><Speed>1</Speed></u:Play></s:Body></s:Envelope>";
        g_ctrl = ctrl; Soap(ctrl, "SetAVTransportURI", body); Sleep(150); Soap(ctrl, "Play", play); ok = true;
      }
      closesocket(u);
      if (ok) break;
    }
  }).detach();
}
void StopDlnaCast() {
  g_castActive.store(false);
  std::string tip = g_lastAdbIp;
  if (tip.empty() && !g_ctrl.empty()) {
    size_t p1 = g_ctrl.find("://");
    if (p1 != std::string::npos) { p1 += 3; size_t p2 = g_ctrl.find(":", p1); if (p2 != std::string::npos) tip = g_ctrl.substr(p1, p2 - p1); }
  }
  if (!g_ctrl.empty()) {
    CastLog("Deteniendo reproduccion en TV (SOAP Stop)");
    std::string st = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" ";
    st += "s:encodingStyle=\"http://xmlsoap.org\"><s:Body>";
    st += "<u:Stop xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID></u:Stop></s:Body></s:Envelope>";
    Soap(g_ctrl, "Stop", st);
    g_ctrl.clear();
  }
  if (!tip.empty()) {
    std::wstring ae = ExeDir() + L"adb.exe";
    if (GetFileAttributesW(ae.c_str()) != INVALID_FILE_ATTRIBUTES) {
      std::wstring wIp = ToW(tip);
      CastLog("[ADB] Cerrando reproductor para volver a la TDT/HDMI anterior en " + tip);
      RunAdbCapture(ae, L"-s " + wIp + L":5555 shell input keyevent KEYCODE_BACK");
      Sleep(150);
      RunAdbCapture(ae, L"-s " + wIp + L":5555 shell am force-stop com.android.gallery3d");
      RunAdbCapture(ae, L"-s " + wIp + L":5555 shell am force-stop com.amazon.avod");
    }
    g_lastAdbIp.clear();
  }
}

void CastCustomImageToTv(const std::wstring& imgPath, const std::wstring& titleText, const std::wstring& tgt) {
  (void)titleText;
  int myGen = ++g_castGen;
  g_castActive.store(true);
  RunHttp();
  std::string tf = ToU8(tgt);

  std::thread([imgPath, tf, myGen]() {
    std::wstring dir = ExeDir();
    std::wstring jpgPath = dir + L"alarm_frame.jpg";
    Gdiplus::Bitmap bmp(1920, 1080, PixelFormat24bppRGB); Gdiplus::Graphics g(&bmp);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    Gdiplus::SolidBrush bg(Gdiplus::Color(255, 18, 22, 30)); g.FillRectangle(&bg, 0, 0, 1920, 1080);
    Gdiplus::Image src(imgPath.c_str());
    if (src.GetLastStatus() == Gdiplus::Ok && src.GetWidth() > 0) {
      double sc = (std::min)(1920.0 / src.GetWidth(), 1080.0 / src.GetHeight());
      int dw = (int)(src.GetWidth() * sc), dh = (int)(src.GetHeight() * sc);
      g.DrawImage(&src, (1920 - dw) / 2, (1080 - dh) / 2, dw, dh);
    }
    UINT num = 0, sz = 0; Gdiplus::GetImageEncodersSize(&num, &sz); std::vector<BYTE> bf(sz);
    auto* inf = (Gdiplus::ImageCodecInfo*)bf.data(); Gdiplus::GetImageEncoders(num, sz, inf);
    CLSID cl = {}; for (UINT i = 0; i < num; ++i) if (!wcscmp(inf[i].MimeType, L"image/jpeg")) cl = inf[i].Clsid;
    bmp.Save(jpgPath.c_str(), &cl, 0);

    std::wstring mp4Path = dir + L"alarm_cast.mp4"; DeleteFileW(mp4Path.c_str());
    std::wstring ffExe = (GetFileAttributesW((dir + L"ffmpeg.exe").c_str()) != INVALID_FILE_ATTRIBUTES) ? (dir + L"ffmpeg.exe") : L"ffmpeg.exe";
    std::wstring cmd = L"\"" + ffExe + L"\" -y -loop 1 -framerate 2 -i \"" + jpgPath + L"\" -f lavfi -i \"sine=frequency=880:beep_factor=4:duration=60\" -c:v libx264 -preset ultrafast -tune stillimage -pix_fmt yuv420p -c:a aac -b:a 128k -t 55 -movflags +faststart \"" + mp4Path + L"\"";
    STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {}; std::vector<wchar_t> cb(cmd.begin(), cmd.end()); cb.push_back(0);
    if (CreateProcessW(0, cb.data(), 0, 0, FALSE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) {
      WaitForSingleObject(pi.hProcess, 6000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }

    std::wstring chosen = jpgPath; std::string mime = "image/jpeg"; std::string ext = "alarm.jpg";
    if (GetFileAttributesW(mp4Path.c_str()) != INVALID_FILE_ATTRIBUTES) { chosen = mp4Path; mime = "video/mp4"; ext = "alarm.mp4"; }

    std::ifstream ifs(chosen, std::ios::binary);
    if (ifs.is_open()) {
      std::vector<char> buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
      std::lock_guard<std::mutex> lk(g_mtx); g_mediaBytes = std::move(buf); g_mediaMime = mime; g_mediaExt = ext;
    }

    if (!tf.empty() && g_castGen.load() == myGen) {
      std::string my = LocalIp(tf);
      if (!my.empty()) {
        std::string mu = "http://" + my + ":18923/" + ext;
        std::wstring adb = dir + L"adb.exe";
        if (GetFileAttributesW(adb.c_str()) != INVALID_FILE_ATTRIBUTES) {
          std::wstring wIp = ToW(tf); std::wstring wMime = ToW(mime);
          g_lastAdbIp = tf;
          RunAdbCapture(adb, L"connect " + wIp + L":5555");
          RunAdbCapture(adb, L"-s " + wIp + L":5555 shell input keyevent KEYCODE_WAKEUP");
          RunAdbCapture(adb, L"-s " + wIp + L":5555 shell monkey -p com.ionitech.airscreen -c android.intent.category.LAUNCHER 1"); Sleep(800);
          CastLog("[MAPA+AUDIO] Abriendo en AirScreen via DLNA -> " + mu); StartDlnaCast(-1, L"", tgt);
        }
      }
    }
  }).detach();
}


