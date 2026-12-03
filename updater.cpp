#include "version.h"
#pragma comment(lib, "version.lib")
#include "updater.h"
extern bool optDebugLogs;
#include "options_window.h"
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

  wchar_t sysDir[MAX_PATH] = L"";
  GetSystemDirectoryW(sysDir, MAX_PATH);
  std::wstring curlExe = std::wstring(sysDir) + L"\\curl.exe";
  if (GetFileAttributesW(curlExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
    curlExe = L"curl.exe";
  }

  SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
  HANDLE hRead = NULL, hWrite = NULL;
  if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
    statusCode = GetLastError();
    return false;
  }
  SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

  std::wstring cmdLine = L"\"" + curlExe + L"\" -s -L --ssl-no-revoke --connect-timeout 8 --max-time 60 "
                         L"-A \"Mozilla/5.0 (Windows NT 10.0; Win64; x64) RelojAlarma-Updater/1.0\" "
                         L"-w \"\\n%{http_code}\" \"" + fullUrl + L"\"";

  std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
  cmdBuf.push_back(L'\0');

  STARTUPINFOW si = { sizeof(si) };
  si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = hWrite;
  si.hStdError = hWrite;

  PROCESS_INFORMATION pi = {};
  BOOL ok = CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
  CloseHandle(hWrite);

  if (!ok) {
    statusCode = GetLastError();
    CloseHandle(hRead);
    return false;
  }

  std::string rawOut;
  char buf[4096];
  DWORD bytesRead = 0;
  while (ReadFile(hRead, buf, sizeof(buf), &bytesRead, NULL) && bytesRead > 0) {
    rawOut.append(buf, bytesRead);
  }
  CloseHandle(hRead);

  WaitForSingleObject(pi.hProcess, 65000);
  DWORD exitCode = 0;
  GetExitCodeProcess(pi.hProcess, &exitCode);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);

  size_t lastNl = rawOut.find_last_of('\n');
  if (lastNl != std::string::npos) {
    std::string codeStr = rawOut.substr(lastNl + 1);
    while (!codeStr.empty() && (codeStr.back() == '\r' || codeStr.back() == ' ')) codeStr.pop_back();
    try { statusCode = (DWORD)std::stoul(codeStr); } catch (...) { statusCode = 0; }
    outData = rawOut.substr(0, lastNl);
  }

  if (statusCode == 0 && exitCode != 0) {
    statusCode = 10000 + exitCode;
  }

  return (statusCode == 200 && !outData.empty());
}
void CheckGitHubUpdatesAsync(HWND parentWnd, bool silentIfUpToDate) {
  std::wstring repo = optGithubRepo;
  std::thread([parentWnd, silentIfUpToDate, repo]() {
    std::wstring rawRepo(repo.c_str());
    std::wstring cleanRepo;
    for (wchar_t c : rawRepo) {
      if (c > 32 && c != L'"' && c != L'\'') cleanRepo += c;
    }
    size_t gp = cleanRepo.find(L"github.com");
    if (gp != std::wstring::npos) cleanRepo = cleanRepo.substr(gp + 11);
    size_t rp = cleanRepo.find(L"/releases");
    if (rp != std::wstring::npos) cleanRepo = cleanRepo.substr(0, rp);
    while (!cleanRepo.empty() && cleanRepo.back() == L'/') cleanRepo.pop_back();
    if (cleanRepo.empty()) cleanRepo = L"ReinosDeLeyenda/RelojAlarma";

    wchar_t exePath[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring curExe(exePath);
    std::wstring exeName = curExe.substr(curExe.find_last_of(L"\\/") + 1);

    std::wstring rawTag, remoteVer, dlUrl, notes;
    std::wstring htmlUrl = L"https://github.com/" + cleanRepo + L"/releases";
    DWORD code = 0;

    // 1. Feed Atom (sin rate-limit de API)
    std::wstring atomUrl = L"https://github.com/" + cleanRepo + L"/releases.atom";
    std::string atomXml;
    if (optDebugLogs) {
        FILE* fp = nullptr; wchar_t ep[MAX_PATH] = L""; GetModuleFileNameW(0, ep, MAX_PATH);
        std::wstring s(ep); size_t k = s.find_last_of(L"\\/"); s = (k != std::wstring::npos) ? s.substr(0, k + 1) : L"";
        if (_wfopen_s(&fp, (s + L"startup.log").c_str(), L"a, ccs=UTF-8") == 0 && fp) {
            SYSTEMTIME st; GetLocalTime(&st);
            fwprintf(fp, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [GITHUB] Conectando a Atom: %s\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, atomUrl.c_str());
            fclose(fp);
        }
    }
    if (HttpsGetUrl(atomUrl, atomXml, code)) {
      std::string needle = "/" + ToU8Upd(cleanRepo) + "/releases/tag/";
      size_t tp = atomXml.find(needle);
      if (tp != std::string::npos) {
        tp += needle.size();
        size_t te = atomXml.find_first_of("\"'<> \r\n\t", tp);
        if (te != std::string::npos && te > tp) {
          rawTag = ToWUpd(atomXml.substr(tp, te - tp));
          remoteVer = rawTag;
          if (!remoteVer.empty() && (remoteVer.front() == L'v' || remoteVer.front() == L'V')) {
            remoteVer.erase(0, 1);
          }
          htmlUrl = L"https://github.com/" + cleanRepo + L"/releases/tag/" + rawTag;
          dlUrl = L"https://github.com/" + cleanRepo + L"/releases/download/" + rawTag + L"/" + exeName;
        }
      }
    }

    // 2. Respaldo: API de GitHub Releases (URL corregida)
    std::wstring apiUrl = L"https://api.github.com/repos/" + cleanRepo + L"/releases/latest";
    std::string json;
    if (optDebugLogs) {
        FILE* fp = nullptr; wchar_t ep[MAX_PATH] = L""; GetModuleFileNameW(0, ep, MAX_PATH);
        std::wstring s(ep); size_t k = s.find_last_of(L"\\/"); s = (k != std::wstring::npos) ? s.substr(0, k + 1) : L"";
        if (_wfopen_s(&fp, (s + L"startup.log").c_str(), L"a, ccs=UTF-8") == 0 && fp) {
            SYSTEMTIME st; GetLocalTime(&st);
            fwprintf(fp, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [GITHUB] Conectando a API: %s\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, apiUrl.c_str());
            fclose(fp);
        }
    }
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
        std::wstring err = L"No se pudo conectar con GitHub (" + cleanRepo + L").\nURL: " + apiUrl + L"\nHTTP: " + std::to_wstring(code) +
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
            b << "@echo off\r\n"
              << "cd /d \"%~dp0\"\r\n"
              << "chcp 65001 > nul\r\n"
              << "timeout /t 5 /nobreak > nul\r\n"
              << "if not exist \"" << ToU8Upd(newExe) << "\" goto fail_no_new\r\n"
              << "for %%A in (\"" << ToU8Upd(newExe) << "\") do if %%~zA LSS 1000 goto fail_no_new\r\n"
              << ":retry\r\n"
              << "move /y \"" << ToU8Upd(curExe) << "\" \"" << ToU8Upd(oldExe) << "\" > nul 2>&1\r\n"
              << "if exist \"" << ToU8Upd(curExe) << "\" (\r\n"
              << "    timeout /t 1 /nobreak > nul\r\n"
              << "    goto retry\r\n"
              << ")\r\n"
              << "move /y \"" << ToU8Upd(newExe) << "\" \"" << ToU8Upd(curExe) << "\" > nul 2>&1\r\n"
              << "if not exist \"" << ToU8Upd(curExe) << "\" goto fail_restore\r\n"
              << "start \"\" /b \"" << ToU8Upd(curExe) << "\" > nul 2>&1\r\n"
              << "timeout /t 3 /nobreak > nul\r\n"
              << "del /f /q \"" << ToU8Upd(oldExe) << "\" > nul 2>&1\r\n"
              << "del \"%~f0\"\r\n"
              << "exit /b 0\r\n"
              << ":fail_no_new\r\n"
              << "if exist \"" << ToU8Upd(oldExe) << "\" move /y \"" << ToU8Upd(oldExe) << "\" \"" << ToU8Upd(curExe) << "\" > nul 2>&1\r\n"
              << "del \"%~f0\"\r\n"
              << "exit /b 1\r\n"
              << ":fail_restore\r\n"
              << "if exist \"" << ToU8Upd(oldExe) << "\" move /y \"" << ToU8Upd(oldExe) << "\" \"" << ToU8Upd(curExe) << "\" > nul 2>&1\r\n"
              << "del \"%~f0\"\r\n"
              << "exit /b 1\r\n";
          }
          ShellExecuteW(0, L"open", batPath.c_str(), 0, 0, SW_HIDE);
          // Cerrar TODAS las ventanas del proceso y luego matar el proceso.
          // DestroyWindow desde otro hilo no es fiable, y ExitProcess puede no
          // liberar el .exe si quedan ventanas abiertas (Opciones, etc.).
          EnumWindows([](HWND hwnd, LPARAM) -> BOOL {
              DWORD pid = 0;
              GetWindowThreadProcessId(hwnd, &pid);
              if (pid == GetCurrentProcessId()) PostMessageW(hwnd, WM_CLOSE, 0, 0);
              return TRUE;
          }, 0);
          Sleep(300);
          TerminateProcess(GetCurrentProcess(), 0);
          return;
        }
      }
      ShellExecuteW(0, L"open", htmlUrl.c_str(), 0, 0, SW_SHOWNORMAL);
    }
  }).detach();
}
