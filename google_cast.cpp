#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define SECURITY_WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <security.h>
#include <schannel.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include "google_cast.h"
#include "alarm_manager.h"
#include <vector>
#include <string>
#include <thread>
#include <mutex>
#include <algorithm>
#include <cstdio>
#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
static std::vector<char> g_gcJpg;
static std::mutex g_gcMtx;
static bool g_gcHttpOn = false;
static std::string g_gcLastIp;
static void GcLog(const std::string& m) { wchar_t ep[MAX_PATH]=L""; GetModuleFileNameW(0,ep,MAX_PATH); std::wstring p(ep); size_t i=p.find_last_of(L"\\/"); std::wstring lf=((i!=std::wstring::npos)?p.substr(0,i+1):L"")+L"cast_log.txt"; FILE* f=0; _wfopen_s(&f,lf.c_str(),L"a"); if(f){ fprintf(f,"%s\n",m.c_str()); fclose(f); } }
static std::string U8(const std::wstring& w) {
  if (w.empty()) return "";
  int n = WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0);
  std::vector<char> b(n,0);
  WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,b.data(),n,0,0);
  return std::string(b.data());
}
static std::wstring Wd(const std::string& s) {
  if (s.empty()) return L"";
  int n = MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0);
  std::vector<wchar_t> b(n,0);
  MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,b.data(),n);
  return std::wstring(b.data());
}
static std::string MyLanIp(const std::string& dstIp) {
  SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s == INVALID_SOCKET) return "";
  sockaddr_in d = { AF_INET, htons(8009) };
  d.sin_addr.s_addr = inet_addr(dstIp.c_str());
  if (connect(s,(sockaddr*)&d,sizeof(d))!=0){ closesocket(s); return ""; }
  sockaddr_in l = {}; int ln = sizeof(l);
  getsockname(s,(sockaddr*)&l,&ln); closesocket(s);
  return inet_ntoa(l.sin_addr);
}
static void EnsureGcHttp() {
  if (g_gcHttpOn) return; g_gcHttpOn = true;
  std::thread([](){
    SOCKET s = socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    int opt = 1; setsockopt(s,SOL_SOCKET,SO_REUSEADDR,(char*)&opt,sizeof(opt));
    sockaddr_in a = {AF_INET,htons(18923)}; a.sin_addr.s_addr=INADDR_ANY;
    if (bind(s,(sockaddr*)&a,sizeof(a))!=0 || listen(s,8)!=0) return;
    while (true) {
      SOCKET c = accept(s,0,0); if (c==INVALID_SOCKET) continue;
      std::vector<char> rq(1024); recv(c,rq.data(),1023,0); std::vector<char> j;
      { std::lock_guard<std::mutex> lk(g_gcMtx); j = g_gcJpg; }
      if (!j.empty()) {
        std::string h="HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\n";
        h+="Access-Control-Allow-Origin: *\r\n";
        h+="Content-Length: "+std::to_string(j.size())+"\r\n\r\n";
        send(c,h.c_str(),(int)h.size(),0);
        send(c,j.data(),(int)j.size(),0);
      } closesocket(c);
    }
  }).detach();
}
static void RenderGcAlarmJpeg(int idx, const std::wstring& txt) {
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
    wchar_t ep[MAX_PATH]=L""; GetModuleFileNameW(0,ep,MAX_PATH); std::wstring base(ep);
    size_t sp=base.find_last_of(L"\\/"); base=(sp!=std::wstring::npos)?base.substr(0,sp+1):L"";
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
          std::wstring fp=(rl.find(L':')!=std::wstring::npos)?rl:(base+rl);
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
  IStream* st=0; if(CreateStreamOnHGlobal(0,TRUE,&st)==S_OK){
    bmp.Save(st,&cl,0); STATSTG sg={}; st->Stat(&sg,STATFLAG_NONAME);
    ULONG ln=(ULONG)sg.cbSize.QuadPart; LARGE_INTEGER z={}; st->Seek(z,STREAM_SEEK_SET,0);
    std::vector<char> out(ln); ULONG rd=0; st->Read(out.data(),ln,&rd); st->Release();
    std::lock_guard<std::mutex> lk(g_gcMtx); g_gcJpg=std::move(out);
  }
}
static void PutVarint(std::vector<uint8_t>& o, uint64_t v) {
  while (v >= 0x80) { o.push_back((uint8_t)((v & 0x7F) | 0x80)); v >>= 7; }
  o.push_back((uint8_t)v);
}
static void PutStrField(std::vector<uint8_t>& o, int fn, const std::string& s) {
  PutVarint(o, (uint64_t)((fn << 3) | 2)); PutVarint(o, s.size());
  o.insert(o.end(), s.begin(), s.end());
}
static std::vector<uint8_t> BuildCastPkt(const std::string& src, const std::string& dst, const std::string& ns, const std::string& json) {
  std::vector<uint8_t> m;
  PutVarint(m, (1 << 3) | 0); PutVarint(m, 0);
  PutStrField(m, 2, src); PutStrField(m, 3, dst); PutStrField(m, 4, ns);
  PutVarint(m, (5 << 3) | 0); PutVarint(m, 0);
  PutStrField(m, 6, json);
  uint32_t len = (uint32_t)m.size();
  std::vector<uint8_t> pkt(4 + len);
  pkt[0] = (uint8_t)((len >> 24) & 0xFF); pkt[1] = (uint8_t)((len >> 16) & 0xFF);
  pkt[2] = (uint8_t)((len >> 8) & 0xFF); pkt[3] = (uint8_t)(len & 0xFF);
  memcpy(pkt.data() + 4, m.data(), len); return pkt;
}
struct TlsCastConn {
  SOCKET s = INVALID_SOCKET; CredHandle cred = {}; CtxtHandle ctx = {};
  SecPkgContext_StreamSizes sz = {}; bool ok = false;
  bool Connect(const std::string& ip) {
    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return false;
    DWORD to = 3000; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&to, sizeof(to));
    sockaddr_in a = { AF_INET, htons(8009) }; a.sin_addr.s_addr = inet_addr(ip.c_str());
    if (connect(s, (sockaddr*)&a, sizeof(a)) != 0) return false;
    SCHANNEL_CRED sc = { SCHANNEL_CRED_VERSION };
    sc.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION;
    if (AcquireCredentialsHandleW(0, (LPWSTR)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, 0, &sc, 0, 0, &cred, 0) != SEC_E_OK) return false;
    DWORD flg = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_MANUAL_CRED_VALIDATION;
    SecBuffer ob = { 0, SECBUFFER_TOKEN, 0 }; SecBufferDesc obd = { SECBUFFER_VERSION, 1, &ob };
    DWORD outFlg = 0;
    SECURITY_STATUS st = InitializeSecurityContextW(&cred, 0, (LPWSTR)L"chromecast", flg, 0, 0, 0, 0, &ctx, &obd, &outFlg, 0);
    if (st != SEC_I_CONTINUE_NEEDED) return false;
    send(s, (char*)ob.pvBuffer, ob.cbBuffer, 0); FreeContextBuffer(ob.pvBuffer);
    std::vector<char> rx;
    while (st == SEC_I_CONTINUE_NEEDED || st == SEC_E_INCOMPLETE_MESSAGE) {
      char tmp[4096]; int r = recv(s, tmp, sizeof(tmp), 0); if (r <= 0) return false;
      rx.insert(rx.end(), tmp, tmp + r);
      SecBuffer ib[2] = { {(ULONG)rx.size(), SECBUFFER_TOKEN, rx.data()}, {0, SECBUFFER_EMPTY, 0} };
      SecBufferDesc ibd = { SECBUFFER_VERSION, 2, ib };
      ob = { 0, SECBUFFER_TOKEN, 0 }; obd = { SECBUFFER_VERSION, 1, &ob };
      st = InitializeSecurityContextW(&cred, &ctx, 0, flg, 0, 0, &ibd, 0, &ctx, &obd, &outFlg, 0);
      if (ob.cbBuffer > 0 && ob.pvBuffer) { send(s, (char*)ob.pvBuffer, ob.cbBuffer, 0); FreeContextBuffer(ob.pvBuffer); }
      if (ib[1].BufferType == SECBUFFER_EXTRA) rx.erase(rx.begin(), rx.end() - ib[1].cbBuffer);
      else if (st != SEC_E_INCOMPLETE_MESSAGE) rx.clear();
    }
    if (st != SEC_E_OK) return false;
    QueryContextAttributesW(&ctx, SECPKG_ATTR_STREAM_SIZES, &sz); ok = true; return true;
  }
  void Send(const std::vector<uint8_t>& data) {
    if (!ok) return;
    std::vector<char> b(sz.cbHeader + data.size() + sz.cbTrailer);
    memcpy(b.data() + sz.cbHeader, data.data(), data.size());
    SecBuffer sb[4] = { {sz.cbHeader, SECBUFFER_STREAM_HEADER, b.data()}, {(ULONG)data.size(), SECBUFFER_DATA, b.data() + sz.cbHeader}, {sz.cbTrailer, SECBUFFER_STREAM_TRAILER, b.data() + sz.cbHeader + data.size()}, {0, SECBUFFER_EMPTY, 0} };
    SecBufferDesc sbd = { SECBUFFER_VERSION, 4, sb };
    if (EncryptMessage(&ctx, 0, &sbd, 0) == SEC_E_OK) send(s, b.data(), sb[0].cbBuffer + sb[1].cbBuffer + sb[2].cbBuffer, 0);
  }
  std::string RecvText() {
    if (!ok) return "";
    std::vector<char> rx; std::string out;
    for (int t = 0; t < 6; ++t) {
      char tmp[4096]; int r = recv(s, tmp, sizeof(tmp), 0); if (r <= 0) break;
      rx.insert(rx.end(), tmp, tmp + r);
      SecBuffer sb[4] = { {(ULONG)rx.size(), SECBUFFER_DATA, rx.data()}, {0,0,0}, {0,0,0}, {0,0,0} };
      SecBufferDesc sbd = { SECBUFFER_VERSION, 4, sb };
      if (DecryptMessage(&ctx, &sbd, 0, 0) == SEC_E_OK) {
        for (int i = 0; i < 4; ++i) if (sb[i].BufferType == SECBUFFER_DATA) out.append((char*)sb[i].pvBuffer, sb[i].cbBuffer);
        if (out.find("transportId") != std::string::npos) break;
        rx.clear();
      }
    } return out;
  }
  ~TlsCastConn() { if (ok) DeleteSecurityContext(&ctx); if (s != INVALID_SOCKET) closesocket(s); }
};
void StartGoogleCast(int idx, const std::wstring& txt, const std::wstring& targetIp) {
  std::string ip = U8(targetIp); if (ip.empty()) return;
  EnsureGcHttp(); RenderGcAlarmJpeg(idx, txt); g_gcLastIp = ip;
  std::thread([ip]() { for (int tryIdx = 0; tryIdx < 3; ++tryIdx) { if (tryIdx > 0) Sleep(4500); std::string my = MyLanIp(ip); if (my.empty()) return;
    std::string url = "http://" + my + ":18923/alarm.jpg";
    GcLog("Intentando TLS 8009 a " + ip + " con URL " + url); TlsCastConn c; if (!c.Connect(ip)) { GcLog("ERROR: Fallo conexion TLS 8009"); continue; } GcLog("TLS 8009 OK, lanzando CC1AD845");
    c.Send(BuildCastPkt("sender-0", "receiver-0", "urn:x-cast:com.google.cast.tp.connection", "{\"type\":\"CONNECT\"}"));
    c.Send(BuildCastPkt("sender-0", "receiver-0", "urn:x-cast:com.google.cast.receiver", "{\"type\":\"LAUNCH\",\"appId\":\"CC1AD845\",\"requestId\":1}"));
    std::string st = c.RecvText(); std::string tid;
    size_t p = st.find("\"transportId\":\"");
    if (p != std::string::npos) { p += 15; size_t e = st.find("\"", p); if (e != std::string::npos) tid = st.substr(p, e - p); }
    if (tid.empty()) { Sleep(1200); st = c.RecvText(); p = st.find("\"transportId\":\""); if (p != std::string::npos) { p += 15; size_t e = st.find("\"", p); if (e != std::string::npos) tid = st.substr(p, e - p); } }
    if (tid.empty()) { GcLog("ERROR: No se recibio transportId: " + st); continue; } GcLog("transportId=" + tid);
    c.Send(BuildCastPkt("sender-0", tid, "urn:x-cast:com.google.cast.tp.connection", "{\"type\":\"CONNECT\"}"));
    std::string ld = "{\"type\":\"LOAD\",\"requestId\":2,\"autoplay\":true,\"media\":{\"contentId\":\"" + url + "\",\"streamType\":\"BUFFERED\",\"contentType\":\"image/jpeg\"}}";
    c.Send(BuildCastPkt("sender-0", tid, "urn:x-cast:com.google.cast.media", ld)); GcLog("LOAD enviado correctamente"); Sleep(2500); break; } }).detach();
}
void StopGoogleCast() {
  std::string ip = g_gcLastIp; if (ip.empty()) return; g_gcLastIp.clear();
  std::thread([ip]() {
    GcLog("Intentando TLS 8009 a " + ip + " con URL " + url); TlsCastConn c; if (!c.Connect(ip)) { GcLog("ERROR: Fallo conexion TLS 8009"); continue; } GcLog("TLS 8009 OK, lanzando CC1AD845");
    c.Send(BuildCastPkt("sender-0", "receiver-0", "urn:x-cast:com.google.cast.tp.connection", "{\"type\":\"CONNECT\"}"));
    c.Send(BuildCastPkt("sender-0", "receiver-0", "urn:x-cast:com.google.cast.receiver", "{\"type\":\"STOP\",\"requestId\":9}"));
    Sleep(400);
  }).detach();
}





