#include "version.h"
#pragma comment(lib, "version.lib")
#include "updater.h"
#include <winhttp.h>
#include <shellapi.h>
#include <thread>
#include <vector>
#include <fstream>
#include <regex>
#include <algorithm>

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
        std::wstring fv(buf);
        if (fv != L"1.0.0") return fv;
      }
    }
  }
  std::wstring gv = APP_GIT_VERSION;
  size_t d = gv.find(L'-');
  if (d != std::wstring::npos) gv = gv.substr(0, d);
  if (!gv.empty() && (gv.front() == L'v' || gv.front() == L'V')) gv.erase(0, 1);
  return gv.empty() ? L"0.0.0" : gv;
}

static std::string ToU8Upd(const std::wstring& w) {
  if (w.empty()) return "";
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, 0, 0, 0, 0);
  std::vector<char> b(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b.data(), n, 0, 0);
  return std::string(b.data());
}

static std::wstring ToWUpd(const std::string& s) {
  if (s.empty()) return L"";
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, 0, 0);
  std::vector<wchar_t> b(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, b.data(), n);
  return std::wstring(b.data());
}
static std::string ExtractJsonStr(const std::string& j, const std::string& key, size_t startPos = 0) {
  std::string pat = "\"" + key + "\"";
  size_t p = j.find(pat, startPos);
  if (p == std::string::npos) return "";
  p = j.find(":", p + pat.size());
  if (p == std::string::npos) return "";
  p = j.find("\"", p + 1);
  if (p == std::string::npos) return "";
  ++p;
  std::string out;
  for (; p < j.size(); ++p) {
    if (j.at(p) == '\\' && p + 1 < j.size()) {
      char nx = j.at(++p);
      if (nx == 'n') out += '\n';
      else if (nx != 'r') out += nx;
    } else if (j.at(p) == '"') break;
    else out += j.at(p);
  }
  return out;
}

static std::vector<int> ParseVerNums(const std::wstring& v) {
  std::vector<int> r;
  int cur = 0;
  bool inNum = false;
  for (wchar_t c : v) {
    if (c >= L'0' && c <= L'9') {
      cur = cur * 10 + (c - L'0');
      inNum = true;
    } else if (inNum) {
      r.push_back(cur);
      cur = 0;
      inNum = false;
    }
  }
  if (inNum) r.push_back(cur);
  return r.empty() ? std::vector<int>{0} : r;
}

static bool IsRemoteNewer(const std::wstring& remote, const std::wstring& local) {
  auto a = ParseVerNums(remote);
  auto b = ParseVerNums(local);
  size_t maxLen = (std::max)(a.size(), b.size());
  a.resize(maxLen, 0);
  b.resize(maxLen, 0);
  for (size_t i = 0; i < maxLen; ++i) {
    if (a[i] != b[i]) return a[i] > b[i];
  }
  return false;
}

static bool HttpsGetUrl(const std::wstring& fullUrl, std::string& outData, DWORD& statusCode) {
  outData.clear();
  statusCode = 0;

  URL_COMPONENTS urlComp = {};
  urlComp.dwStructSize = sizeof(urlComp);
  wchar_t hostName[256] = {};
  wchar_t urlPath[2048] = {};
  urlComp.lpszHostName = hostName;
  urlComp.dwHostNameLength = _countof(hostName);
  urlComp.lpszUrlPath = urlPath;
  urlComp.dwUrlPathLength = _countof(urlPath);

  if (!WinHttpCrackUrl(fullUrl.c_str(), (DWORD)fullUrl.length(), 0, &urlComp)) {
    return false;
  }

  HINTERNET hSession = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) RelojAlarma-Updater/1.0",
                                   WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSession) return false;

  WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 60000);

  HINTERNET hConnect = WinHttpConnect(hSession, hostName, urlComp.nPort, 0);
  if (!hConnect) {
    WinHttpCloseHandle(hSession);
    return false;
  }

  DWORD flags = (urlComp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", urlPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!hRequest) {
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return false;
  }

  DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
  WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

  bool success = false;
  if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(hRequest, NULL)) {
    DWORD dwSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &dwSize, WINHTTP_NO_HEADER_INDEX);

    if (statusCode == 200) {
      DWORD bytesAvailable = 0;
      while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
        std::vector<char> buffer(bytesAvailable);
        DWORD bytesRead = 0;
        if (WinHttpReadData(hRequest, buffer.data(), bytesAvailable, &bytesRead) && bytesRead > 0) {
          outData.append(buffer.data(), bytesRead);
        }
      }
      success = !outData.empty();
    }
  }

  WinHttpCloseHandle(hRequest);
  WinHttpCloseHandle(hConnect);
  WinHttpCloseHandle(hSession);
  return success;
}
void CheckGitHubUpdatesAsync(HWND parentWnd, bool silentIfUpToDate) {
  std::wstring repo = optGithubRepo;
  std::thread([parentWnd, silentIfUpToDate, repo]() {
    std::wstring cleanRepo = repo;
    size_t gp = cleanRepo.find(L"://://github.com");
    if (gp != std::wstring::npos) cleanRepo = cleanRepo.substr(gp + 14);
    size_t rp = cleanRepo.find(L"/releases");
    if (rp != std::wstring::npos) cleanRepo = cleanRepo.substr(0, rp);
    while (!cleanRepo.empty() && cleanRepo.back() == L'/') cleanRepo.pop_back();

    wchar_t exePath[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring curExe(exePath);
    std::wstring exeName = curExe.substr(curExe.find_last_of(L"\\/") + 1);

    std::wstring rawTag, remoteVer, dlUrl, notes;
    std::wstring htmlUrl = L"https://://github.com" + cleanRepo + L"/releases";
    DWORD code = 0;

    std::wstring atomUrl = L"https://://github.com" + cleanRepo + L"/releases.atom";
    std::string atomXml;
    if (HttpsGetUrl(atomUrl, atomXml, code)) {
      std::string repoUtf8 = ToU8Upd(cleanRepo);
      std::regex tagRegex("/" + repoUtf8 + "/releases/tag/([^\"'<>\\s]+)");
      std::smatch match;
      if (std::regex_search(atomXml, match, tagRegex) && match.size() > 1) {
        rawTag = ToWUpd(match[1].str());
        remoteVer = rawTag;
        if (!remoteVer.empty() && (remoteVer.front() == L'v' || remoteVer.front() == L'V')) {
          remoteVer.erase(0, 1);
        }
        htmlUrl = L"https://://github.com" + cleanRepo + L"/releases/tag/" + rawTag;
        dlUrl = L"https://://github.com" + cleanRepo + L"/releases/download/" + rawTag + L"/" + exeName;
      }
    }

    std::wstring apiUrl = L"https://api.://github.comrepos/" + cleanRepo + L"/releases/latest";
    std::string json;
    if (HttpsGetUrl(apiUrl, json, code)) {
      std::wstring apiTag = ToWUpd(ExtractJsonStr(json, "tag_name"));
      if (!apiTag.empty()) {
        rawTag = apiTag;
        remoteVer = rawTag;
        if (!remoteVer.empty() && (remoteVer.front() == L'v' || remoteVer.front() == L'V')) {
          remoteVer.erase(0, 1);
        }
      }
      std::wstring apiHtml = ToWUpd(ExtractJsonStr(json, "html_url"));
      if (!apiHtml.empty()) htmlUrl = apiHtml;

      notes = ToWUpd(ExtractJsonStr(json, "body"));
      if (notes.size() > 400) notes = notes.substr(0, 400) + L"...";

      size_t pos = 0;
      while ((pos = json.find("\"browser_download_url\"", pos)) != std::string::npos) {
        std::wstring u = ToWUpd(ExtractJsonStr(json, "browser_download_url", pos));
        if (u.find(L".exe") != std::wstring::npos) {
          dlUrl = u;
          break;
        }
        pos += 20;
      }
    } else if (remoteVer.empty()) {
      if (!silentIfUpToDate) {
        std::wstring err = L"No se pudo conectar con GitHub (" + cleanRepo + L").\nHTTP: " + std::to_wstring(code) +
                           L"\n\nComprueba que el repositorio existe y tiene al menos un Release publicado.";
        MessageBoxW(IsWindow(parentWnd) ? parentWnd : NULL, err.c_str(), L"Buscador de Actualizaciones", MB_OK | MB_ICONWARNING);
      }
      return;
    }

    if (!IsRemoteNewer(remoteVer, GetCurrentExeVersion())) {
      if (!silentIfUpToDate) {
        std::wstring okMsg = L"Ya tienes la \u00FAltima versi\u00F3n disponible (v" + GetCurrentExeVersion() + L").";
        MessageBoxW(IsWindow(parentWnd) ? parentWnd : NULL, okMsg.c_str(), L"Actualizaciones", MB_OK | MB_ICONINFORMATION);
      }
      return;
    }

    std::wstring msg = L"\u00A1Nueva versi\u00F3n disponible en GitHub: " + rawTag + L" (actual: v" + GetCurrentExeVersion() + L")!\n\n";
    if (!notes.empty()) msg += notes + L"\n\n";
    msg += L"\u00BFDeseas descargar e instalar la actualizaci\u00F3n ahora?";

    if (MessageBoxW(IsWindow(parentWnd) ? parentWnd : NULL, msg.c_str(), L"Nueva Actualizaci\u00F3n", MB_YESNO | MB_ICONQUESTION) == IDYES) {
      if (!dlUrl.empty() && dlUrl.find(L".exe") != std::wstring::npos) {
        std::string bin;
        DWORD dc = 0;
        if (HttpsGetUrl(dlUrl, bin, dc) && !bin.empty()) {
          std::wstring oldExe = curExe + L".old";
          std::wstring newExe = curExe + L".new";
          std::wstring batPath = curExe + L".bat";

          DeleteFileW(oldExe.c_str());
          {
            std::ofstream f(newExe, std::ios::binary);
            f.write(bin.data(), bin.size());
          }
          {
            std::ofstream b(batPath);
            b << "@echo off\r\nchcp 65001 > nul\r\n"
              << "timeout /t 2 /nobreak > nul\r\n"
              << ":retry\r\n"
              << "move /y \"" << ToU8Upd(curExe) << "\" \"" << ToU8Upd(oldExe) << "\" > nul 2>&1\r\n"
              << "if exist \"" << ToU8Upd(curExe) << "\" (\r\n"
              << "    timeout /t 1 /nobreak > nul\r\n"
              << "    goto retry\r\n"
              << ")\r\n"
              << "move /y \"" << ToU8Upd(newExe) << "\" \"" << ToU8Upd(curExe) << "\" > nul\r\n"
              << "explorer.exe \"" << ToU8Upd(curExe) << "\"\r\n"
              << "timeout /t 3 /nobreak > nul\r\n"
              << "del /f /q \"" << ToU8Upd(oldExe) << "\" > nul 2>&1\r\n"
              << "del \"%~f0\"\r\n";
          }
          ShellExecuteW(0, L"open", batPath.c_str(), 0, 0, SW_HIDE);
          PostQuitMessage(0);
          return;
        }
      }
      ShellExecuteW(0, L"open", htmlUrl.c_str(), 0, 0, SW_SHOWNORMAL);
    }
  }).detach();
}
