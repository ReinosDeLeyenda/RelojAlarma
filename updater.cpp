#include "version.h"
#pragma comment(lib, "version.lib")
#include "updater.h"
#include <winhttp.h>
#include <shellapi.h>
#include <thread>
#include <vector>
#include <fstream>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
std::wstring optGithubRepo = L"ReinosDeLeyenda/RelojAlarma";
std::wstring GetCurrentExeVersion() {
  wchar_t path[MAX_PATH] = L"";
  GetModuleFileNameW(NULL, path, MAX_PATH);
  DWORD dummy = 0, sz = GetFileVersionInfoSizeW(path, &dummy);
  if (sz > 0) {
    std::vector<BYTE> data(sz);
    if (GetFileVersionInfoW(path, 0, sz, data.data())) {
      VS_FIXEDFILEINFO* ffi = nullptr; UINT len = 0;
      if (VerQueryValueW(data.data(), L"\\", (LPVOID*)&ffi, &len) && ffi) {
        wchar_t buf[64] = {};
        if ((ffi->dwFileVersionLS & 0xFFFF) > 0)
          swprintf_s(buf, L"%u.%u.%u.%u", HIWORD(ffi->dwFileVersionMS), LOWORD(ffi->dwFileVersionMS), HIWORD(ffi->dwFileVersionLS), LOWORD(ffi->dwFileVersionLS));
        else
          swprintf_s(buf, L"%u.%u.%u", HIWORD(ffi->dwFileVersionMS), LOWORD(ffi->dwFileVersionMS), HIWORD(ffi->dwFileVersionLS));
        std::wstring fv(buf); if (fv != L"1.0.0") return fv;
      }
    }
  }
  std::wstring gv = APP_GIT_VERSION; size_t d = gv.find(L'-'); if (d != std::wstring::npos) gv = gv.substr(0, d); if (!gv.empty() && gv.front() == L'v') gv.erase(0, 1); return gv.empty() ? L"0.0.0" : gv;
}
static std::string ToU8Upd(const std::wstring& w) {
  if (w.empty()) return "";
  int n = WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,0,0,0,0);
  std::vector<char> b(n,0); WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,b.data(),n,0,0);
  return std::string(b.data());
}
static std::wstring ToWUpd(const std::string& s) {
  if (s.empty()) return L"";
  int n = MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0);
  std::vector<wchar_t> b(n,0); MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,b.data(),n);
  return std::wstring(b.data());
}
static std::string ExtractJsonStr(const std::string& j, const std::string& key, size_t startPos = 0) {
  std::string pat = "\"" + key + "\"";
  size_t p = j.find(pat, startPos); if (p == std::string::npos) return "";
  p = j.find(":", p + pat.size()); if (p == std::string::npos) return "";
  p = j.find("\"", p + 1); if (p == std::string::npos) return ""; ++p;
  std::string out;
  for (; p < j.size(); ++p) {
    if (j.at(p) == '\\' && p + 1 < j.size()) { char nx = j.at(++p); if (nx == 'n') out += '\n'; else if (nx != 'r') out += nx; }
    else if (j.at(p) == '"') break;
    else out += j.at(p);
  }
  return out;
}
static std::vector<int> ParseVerNums(const std::wstring& v) {
  std::vector<int> r; int cur = 0; bool inNum = false;
  for (wchar_t c : v) {
    if (c >= L'0' && c <= L'9') { cur = cur * 10 + (c - L'0'); inNum = true; }
    else if (inNum) { r.push_back(cur); cur = 0; inNum = false; }
  }
  if (inNum) r.push_back(cur); while (r.size() < 3) r.push_back(0); return r;
}
static bool IsRemoteNewer(const std::wstring& remote, const std::wstring& local) {
  auto a = ParseVerNums(remote), b = ParseVerNums(local);
  for (size_t i = 0; i < 3; ++i) { if (a.at(i) != b.at(i)) return a.at(i) > b.at(i); }
  return false;
}
static bool HttpsGetUrl(const std::wstring& fullUrl, std::string& outData, DWORD& statusCode) {
  statusCode = 0; URL_COMPONENTS uc = { sizeof(uc) };
  std::vector<wchar_t> h(256, 0), p(2048, 0);
  uc.lpszHostName = h.data(); uc.dwHostNameLength = 255; uc.lpszUrlPath = p.data(); uc.dwUrlPathLength = 2047;
  if (!WinHttpCrackUrl(fullUrl.c_str(), 0, 0, &uc)) return false;

  HINTERNET s = WinHttpOpen(L"RelojAlarma-Updater/1.0", 1 /*NO_PROXY*/, 0, 0, 0);
  if (!s) s = WinHttpOpen(L"RelojAlarma-Updater/1.0", 1 /*NO_PROXY*/, 0, 0, 0);
  if (!s) return false;

  DWORD tls = 0x00000800 | 0x00002000; // TLS 1.2 + TLS 1.3
  WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof(tls));
  DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
  WinHttpSetOption(s, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));
  WinHttpSetTimeouts(s, 6000, 6000, 10000, 15000);

  HINTERNET c = WinHttpConnect(s, h.data(), uc.nPort, 0); bool ok = false;
  if (c) {
    DWORD fl = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET r = WinHttpOpenRequest(c, L"GET", p.data(), 0, 0, 0, fl);
    if (r) {
      std::wstring hdr = L"Accept: application/vnd.github+json\r\nUser-Agent: RelojAlarma-Updater\r\n";
      if (WinHttpSendRequest(r, hdr.c_str(), (DWORD)hdr.size(), 0, 0, 0, 0) && WinHttpReceiveResponse(r, 0)) {
        DWORD sz = sizeof(statusCode);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 0, &statusCode, &sz, 0);
        DWORD av = 0;
        while (WinHttpQueryDataAvailable(r, &av) && av > 0) {
          std::vector<char> bf(av + 1, 0); DWORD rd = 0;
          if (WinHttpReadData(r, bf.data(), av, &rd) && rd > 0) outData.append(bf.data(), rd);
        }
        ok = (statusCode >= 200 && statusCode < 300);
      } else {
        statusCode = GetLastError();
      }
      WinHttpCloseHandle(r);
    }
    WinHttpCloseHandle(c);
  }
  WinHttpCloseHandle(s);
  return ok;
}
void CheckGitHubUpdatesAsync(HWND parentWnd, bool silentIfUpToDate) {
  std::wstring repo = optGithubRepo;
  std::thread([parentWnd, silentIfUpToDate, repo]() {
    std::wstring cleanRepo = repo;
    size_t gp = cleanRepo.find(L"://github.com");
    if (gp != std::wstring::npos) cleanRepo = cleanRepo.substr(gp + 11);
    size_t rp = cleanRepo.find(L"/releases"); if (rp != std::wstring::npos) cleanRepo = cleanRepo.substr(0, rp);
    while (!cleanRepo.empty() && cleanRepo.back() == L'/') cleanRepo.pop_back();
    std::wstring apiUrl = L"https://api.://github.comrepos/" + cleanRepo + L"/releases/latest";
    std::string json; DWORD code = 0;
    if (!HttpsGetUrl(apiUrl, json, code)) {
      if (!silentIfUpToDate) {
        std::wstring err = L"No se pudo conectar con GitHub (" + cleanRepo + L").\nHTTP: " + std::to_wstring(code) + L"\n\nComprueba que el repositorio existe y tiene al menos un Release publicado.";
        MessageBoxW(IsWindow(parentWnd) ? parentWnd : NULL, err.c_str(), L"Buscador de Actualizaciones", MB_OK | MB_ICONWARNING);
      } return;
    }
    std::wstring tag = ToWUpd(ExtractJsonStr(json, "tag_name"));
    std::wstring htmlUrl = ToWUpd(ExtractJsonStr(json, "html_url"));
    std::wstring notes = ToWUpd(ExtractJsonStr(json, "body"));
    if (notes.size() > 400) notes = notes.substr(0, 400) + L"...";
    if (!IsRemoteNewer(tag, GetCurrentExeVersion())) {
      if (!silentIfUpToDate) {
        std::wstring okMsg = L"Ya tienes la \u00FAltima versi\u00F3n disponible (v" + std::wstring(GetCurrentExeVersion()) + L").";
        MessageBoxW(IsWindow(parentWnd) ? parentWnd : NULL, okMsg.c_str(), L"Actualizaciones", MB_OK | MB_ICONINFORMATION);
      } return;
    }
    std::wstring dlUrl; size_t pos = 0;
    while ((pos = json.find("\"browser_download_url\"", pos)) != std::string::npos) {
      std::wstring u = ToWUpd(ExtractJsonStr(json, "browser_download_url", pos));
      if (u.find(L".exe") != std::wstring::npos) { dlUrl = u; break; }
      if (dlUrl.empty()) dlUrl = u;
      pos += 20;
    }
    std::wstring msg = L"\u00A1Nueva versi\u00F3n disponible en GitHub: " + tag + L" (actual: v" + std::wstring(GetCurrentExeVersion()) + L")!\n\n" + notes + L"\n\n\u00BFDeseas descargar e instalar la actualizaci\u00F3n ahora?";
    if (MessageBoxW(IsWindow(parentWnd) ? parentWnd : NULL, msg.c_str(), L"Nueva Actualizaci\u00F3n", MB_YESNO | MB_ICONQUESTION) == IDYES) {
      if (!dlUrl.empty() && dlUrl.find(L".exe") != std::wstring::npos) {
        std::string bin; DWORD dc = 0;
        if (HttpsGetUrl(dlUrl, bin, dc) && !bin.empty()) {
          wchar_t ep[MAX_PATH] = L""; GetModuleFileNameW(0, ep, MAX_PATH);
          std::wstring curExe(ep), newExe = curExe + L".new", batPath = curExe + L".bat";
          { std::ofstream f(newExe, std::ios::binary); f.write(bin.data(), bin.size()); }
          { std::ofstream b(batPath); b << "@echo off\r\ntimeout /t 2 /nobreak >nul\r\nmove /y \"" << ToU8Upd(newExe) << "\" \"" << ToU8Upd(curExe) << "\"\r\nstart \"\" \"" << ToU8Upd(curExe) << "\"\r\ndel \"%~f0\"\r\n"; }
          ShellExecuteW(0, L"open", batPath.c_str(), 0, 0, SW_HIDE);
          PostQuitMessage(0);
          return;
        }
      }
      ShellExecuteW(0, L"open", htmlUrl.empty() ? L"https://github.com" : htmlUrl.c_str(), 0, 0, SW_SHOWNORMAL);
    }
  }).detach();
}




