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
#include <algorithm>
#include <cstdio>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
static std::vector<char> g_jpg; static std::mutex g_mtx;
static bool g_srv = false; static std::string g_ctrl;
static std::string ToU8(const std::wstring& w) {
  if (w.empty()) return "";
  int n = WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0);
  std::vector<char> b(n,0); WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,b.data(),n,0,0);
  return std::string(b.data());
}
static std::wstring ToW(const std::string& s) {
  if (s.empty()) return L"";
  int n = MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0);
  std::vector<wchar_t> b(n,0); MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,b.data(),n);
  return std::wstring(b.data());
}
static std::string Low(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c); return s;
}
static std::string LocalIp(const std::string& dstIp) {
  SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in d = { AF_INET, htons(1900) }; d.sin_addr.s_addr = inet_addr(dstIp.c_str());
  if (connect(s,(sockaddr*)&d,sizeof(d))!=0){ closesocket(s); return ""; }
  sockaddr_in l = {}; int ln = sizeof(l); getsockname(s,(sockaddr*)&l,&ln);
  closesocket(s); return inet_ntoa(l.sin_addr);
}
static void RunHttp() {
  if (g_srv) return; g_srv = true;
  std::thread([](){
    SOCKET s = socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    int opt = 1; setsockopt(s,SOL_SOCKET,SO_REUSEADDR,(char*)&opt,sizeof(opt));
    sockaddr_in a = {AF_INET,htons(18923)}; a.sin_addr.s_addr=INADDR_ANY;
    if (bind(s,(sockaddr*)&a,sizeof(a))!=0 || listen(s,8)!=0) return;
    while (true) {
      SOCKET c = accept(s,0,0); if (c==INVALID_SOCKET) continue;
      std::vector<char> b(1024); recv(c,b.data(),1023,0); std::vector<char> j;
      { std::lock_guard<std::mutex> lk(g_mtx); j = g_jpg; }
      if (!j.empty()) {
        std::string h="HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\n";
        h+="transferMode.dlna.org: Interactive\r\n";
        h+="contentFeatures.dlna.org: DLNA.ORG_PN=JPEG_LRG;DLNA.ORG_OP=01;DLNA.ORG_FLAGS=00F00000000000000000000000000000\r\n";
        h+="Content-Length: "+std::to_string(j.size())+"\r\nConnection: close\r\n\r\n";
        send(c,h.c_str(),(int)h.size(),0); send(c,j.data(),(int)j.size(),0);
      } closesocket(c);
    }
  }).detach();
}
static void MakeJpg(int idx, const std::wstring& txt) {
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
    std::lock_guard<std::mutex> lk(g_mtx); g_jpg=std::move(out);
  }
}
static std::string HttpGet(const std::string& url) {
  std::wstring wu=ToW(url); URL_COMPONENTS uc={sizeof(uc)}; std::vector<wchar_t> h(256,0),p(1024,0);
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
  std::wstring wu=ToW(url); URL_COMPONENTS uc={sizeof(uc)}; std::vector<wchar_t> h(256,0),p(1024,0);
  uc.lpszHostName=h.data(); uc.dwHostNameLength=255; uc.lpszUrlPath=p.data(); uc.dwUrlPathLength=1023;
  if(!WinHttpCrackUrl(wu.c_str(),0,0,&uc)) return;
  HINTERNET s=WinHttpOpen(L"DLNA/1.0",1,0,0,0); if(!s) return;
  HINTERNET c=WinHttpConnect(s,h.data(),uc.nPort,0);
  if(c){ HINTERNET r=WinHttpOpenRequest(c,L"POST",p.data(),0,0,0,0);
    if(r){ std::wstring hd=L"Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPACTION: \"urn:schemas-upnp-org:service:AVTransport:1#"+ToW(act)+L"\"\r\n";
      WinHttpSendRequest(r,hd.c_str(),(DWORD)hd.size(),(LPVOID)xml.c_str(),(DWORD)xml.size(),(DWORD)xml.size(),0);
      WinHttpReceiveResponse(r,0); WinHttpCloseHandle(r);
    } WinHttpCloseHandle(c);
  } WinHttpCloseHandle(s);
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
  RunHttp(); MakeJpg(idx, txt); std::string tf=ToU8(tgt);
  std::thread([tf](){
    for(int tryN=0; tryN<2; ++tryN){
      if(tryN>0) Sleep(4500);
      SOCKET u=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP); if(u==INVALID_SOCKET) continue;
      DWORD to=2000; setsockopt(u,SOL_SOCKET,SO_RCVTIMEO,(char*)&to,sizeof(to));
      if(!tf.empty()){ std::string my=LocalIp(tf); if(!my.empty()){ sockaddr_in la={AF_INET}; la.sin_addr.s_addr=inet_addr(my.c_str()); bind(u,(sockaddr*)&la,sizeof(la)); } }
      std::string q="M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n";
      q+="MAN: \"ssdp:discover\"\r\nMX: 2\r\nST: urn:schemas-upnp-org:service:AVTransport:1\r\n\r\n";
      sockaddr_in d={AF_INET,htons(1900)}; d.sin_addr.s_addr=inet_addr("239.255.255.250");
      sendto(u,q.c_str(),(int)q.size(),0,(sockaddr*)&d,sizeof(d));
      if(!tf.empty()){ d.sin_addr.s_addr=inet_addr(tf.c_str()); sendto(u,q.c_str(),(int)q.size(),0,(sockaddr*)&d,sizeof(d)); }
      std::set<std::string> seen; std::vector<char> b(2048,0); sockaddr_in sr={}; int sl=sizeof(sr);
      bool sentOk=false; ULONGLONG t0=GetTickCount64();
      while(GetTickCount64()-t0<2200){
        int r=recvfrom(u,b.data(),2047,0,(sockaddr*)&sr,&sl); if(r<=0) break;
        std::string pkt(b.data(),r), ip=inet_ntoa(sr.sin_addr);
        if(!tf.empty() && ip!=tf) continue;
        size_t lp=Low(pkt).find("location:"); if(lp==std::string::npos) continue;
        size_t eol=pkt.find("\r\n",lp); std::string loc=pkt.substr(lp+9,(eol==std::string::npos?pkt.size():eol)-(lp+9));
        while(!loc.empty() && (loc.front()==' '||loc.front()=='\t')) loc.erase(0,1);
        if(!seen.insert(loc).second) continue;
        std::string xml=HttpGet(loc), ctrl=GetCtrlUrl(loc,xml); if(ctrl.empty()) continue;
        std::string my=LocalIp(ip); if(my.empty()) continue;
        std::string mu="http://"+my+":18923/alarm.jpg";
        std::string didl="&lt;DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" ";
        didl+="xmlns:dc=\"http://purl.org\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\"&gt;";
        didl+="&lt;item id=\"0\" parentID=\"-1\" restricted=\"1\"&gt;&lt;dc:title&gt;Alarma&lt;/dc:title&gt;";
        didl+="&lt;upnp:class&gt;object.item.imageItem.photo&lt;/upnp:class&gt;";
        didl+="&lt;res protocolInfo=\"http-get:*:image/jpeg:DLNA.ORG_PN=JPEG_LRG\"&gt;"+mu+"&lt;/res&gt;&lt;/item&gt;&lt;/DIDL-Lite&gt;";
        std::string body="<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" ";
        body+="s:encodingStyle=\"http://xmlsoap.org\"><s:Body>";
        body+="<u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">";
        body+="<InstanceID>0</InstanceID><CurrentURI>"+mu+"</CurrentURI><CurrentURIMetaData>"+didl+"</CurrentURIMetaData>";
        body+="</u:SetAVTransportURI></s:Body></s:Envelope>";
        std::string play="<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" ";
        play+="s:encodingStyle=\"http://xmlsoap.org\"><s:Body>";
        play+="<u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><Speed>1</Speed></u:Play>";
        play+="</s:Body></s:Envelope>";
        g_ctrl=ctrl; Soap(ctrl,"SetAVTransportURI",body); Sleep(150); Soap(ctrl,"Play",play); sentOk=true;
      } closesocket(u); if(sentOk) break;
    }
  }).detach();
}
void StopDlnaCast() {
  if(g_ctrl.empty()) return;
  std::string st="<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://xmlsoap.org\" ";
  st+="s:encodingStyle=\"http://xmlsoap.org\"><s:Body>";
  st+="<u:Stop xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID></u:Stop></s:Body></s:Envelope>";
  Soap(g_ctrl,"Stop",st); g_ctrl.clear();
}
