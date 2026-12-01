#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <winhttp.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include "dlna_cast.h"
#include <vector>
#include <thread>
#include <mutex>
#include <set>
#include <algorithm>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
static std::vector<char> g_jpg; static std::mutex g_mtx;
static bool g_srv = false; static std::string g_ctrl;
static std::string ToU8(const std::wstring& w) {
  int n = WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0);
  std::string s(n,0); WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,&s[0],n,0,0);
  if (!s.empty() && s.back()==0) s.pop_back(); return s;
}
static std::wstring ToW(const std::string& s) {
  int n = MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0);
  std::wstring w(n,0); MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,&w[0],n);
  if (!w.empty() && w.back()==0) w.pop_back(); return w;
}
static std::string Low(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c); return s;
}
static std::string LocalIp(const std::string& dstIp) {
  SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in d = { AF_INET, htons(80) };
  d.sin_addr.s_addr = inet_addr(dstIp.c_str());
  if (connect(s,(sockaddr*)&d,sizeof(d))!=0){ closesocket(s); return ""; }
  sockaddr_in l = {}; int ln = sizeof(l); getsockname(s,(sockaddr*)&l,&ln);
  closesocket(s); return inet_ntoa(l.sin_addr);
}
static void RunHttp() {
  if (g_srv) return; g_srv = true;
  std::thread([](){
    SOCKET s = socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    sockaddr_in a = {AF_INET,htons(18923)}; a.sin_addr.s_addr=INADDR_ANY;
    if (bind(s,(sockaddr*)&a,sizeof(a))!=0 || listen(s,5)!=0) return;
    while (true) {
      SOCKET c = accept(s,0,0); if (c==INVALID_SOCKET) continue;
      char b[512]; recv(c,b,511,0); std::vector<char> j;
      { std::lock_guard<std::mutex> lk(g_mtx); j = g_jpg; }
      if (!j.empty()) {
        std::string h="HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\n";
        h+="Content-Length: "+std::to_string(j.size())+"\r\n\r\n";
        send(c,h.c_str(),(int)h.size(),0); send(c,j.data(),(int)j.size(),0);
      } closesocket(c);
    }
  }).detach();
}
static void MakeJpg(const std::wstring& txt) {
  Gdiplus::Bitmap bmp(1920,1080,PixelFormat24bppRGB); Gdiplus::Graphics g(&bmp);
  Gdiplus::SolidBrush bg(Gdiplus::Color(255,150,15,15)); g.FillRectangle(&bg,0,0,1920,1080);
  Gdiplus::FontFamily ff(L"Segoe UI"); Gdiplus::StringFormat sf;
  sf.SetAlignment(Gdiplus::StringAlignmentCenter); sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  Gdiplus::SolidBrush wh(Gdiplus::Color(255,255,255,255));
  Gdiplus::Font fn(&ff,80,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
  Gdiplus::RectF rc(60,60,1800,960); g.DrawString(txt.c_str(),-1,&fn,rc,&sf,&wh);
  UINT num=0,sz=0; Gdiplus::GetImageEncodersSize(&num,&sz); std::vector<BYTE> bf(sz);
  auto* inf=(Gdiplus::ImageCodecInfo*)bf.data(); Gdiplus::GetImageEncoders(num,sz,inf);
  CLSID cl={}; for(UINT i=0;i<num;++i) if(!wcscmp(inf[i].MimeType,L"image/jpeg")) cl=inf[i].Clsid;
  IStream* st=0; if(CreateStreamOnHGlobal(0,TRUE,&st)==S_OK){
    bmp.Save(st,&cl,0); STATSTG sg={}; st->Stat(&sg,STATFLAG_NONAME);
    ULONG ln=(ULONG)sg.cbSize.QuadPart; LARGE_INTEGER z={}; st->Seek(z,STREAM_SEEK_SET,0);
    std::vector<char> out(ln); ULONG rd=0; st->Read(out.data(),ln,&rd); st->Release();
    std::lock_guard<std::mutex> lk(g_mtx); g_jpg=std::move(out);
  }
}
static void Soap(const std::string& url, const std::string& act, const std::string& xml) {
  std::wstring wu=ToW(url); URL_COMPONENTS uc={sizeof(uc)}; wchar_t h[256]={},p[1024]={};
  uc.lpszHostName=h; uc.dwHostNameLength=255; uc.lpszUrlPath=p; uc.dwUrlPathLength=1023;
  if(!WinHttpCrackUrl(wu.c_str(),0,0,&uc)) return;
  HINTERNET s=WinHttpOpen(L"DLNA/1.0",1,0,0,0); HINTERNET c=WinHttpConnect(s,h,uc.nPort,0);
  HINTERNET r=WinHttpOpenRequest(c,L"POST",p,0,0,0,0);
  std::wstring hd=L"Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPACTION: \"urn:schemas-upnp-org:service:AVTransport:1#"+ToW(act)+L"\"\r\n";
  WinHttpSendRequest(r,hd.c_str(),(DWORD)hd.size(),(LPVOID)xml.c_str(),(DWORD)xml.size(),(DWORD)xml.size(),0);
  WinHttpReceiveResponse(r,0); WinHttpCloseHandle(r); WinHttpCloseHandle(c); WinHttpCloseHandle(s);
}
void StartDlnaCast(int, const std::wstring& txt, const std::wstring& tgt) {
  RunHttp(); MakeJpg(txt); std::string tf=ToU8(tgt);
  std::thread([tf](){
    SOCKET u=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP); DWORD to=2000;
    setsockopt(u,SOL_SOCKET,SO_RCVTIMEO,(char*)&to,sizeof(to));
    sockaddr_in d={AF_INET,htons(1900)}; d.sin_addr.s_addr=inet_addr("239.255.255.250");
    const char* q="M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: urn:schemas-upnp-org:service:AVTransport:1\r\n\r\n";
    sendto(u,q,(int)strlen(q),0,(sockaddr*)&d,sizeof(d));
    char b[2048]; sockaddr_in sr={}; int sl=sizeof(sr);
    while(recvfrom(u,b,2047,0,(sockaddr*)&sr,&sl)>0){
      std::string ip=inet_ntoa(sr.sin_addr), my=LocalIp(ip); if(my.empty()) continue;
      if(!tf.empty() && ip!=tf) continue;
      std::string mu="http://"+my+":18923/alarm.jpg";
      std::string body="<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><CurrentURI>"+mu+"</CurrentURI><CurrentURIMetaData></CurrentURIMetaData></u:SetAVTransportURI></s:Body></s:Envelope>";
      std::string play="<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><Speed>1</Speed></u:Play></s:Body></s:Envelope>";
      g_ctrl="http://"+ip+":9197/upnp/control/AVTransport1"; Soap(g_ctrl,"SetAVTransportURI",body); Soap(g_ctrl,"Play",play);
    } closesocket(u);
  }).detach();
}
void StopDlnaCast() {
  if(g_ctrl.empty()) return;
  std::string st="<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" s:encodingStyle=\"http://xmlsoap.org\"><s:Body><u:Stop xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID></u:Stop></s:Body></s:Envelope>";
  Soap(g_ctrl,"Stop",st); g_ctrl.clear();
}


