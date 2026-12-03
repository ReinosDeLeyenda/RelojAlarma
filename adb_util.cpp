#include "adb_util.h"
#include "paths.h"
#include "applog.h"
#include "strutil.h"
#include <vector>

std::wstring FindBinTool(const wchar_t* exeName) {
    std::wstring dir = GetExeDir();
    AppLog(L"ADB", L"ExeDir = " + dir);

    std::wstring inBin = dir + L"bin\\" + exeName;
    if (GetFileAttributesW(inBin.c_str()) != INVALID_FILE_ATTRIBUTES) {
        AppLog(L"ADB", L"Encontrado en bin: " + inBin);
        return inBin;
    }

    std::wstring inRoot = dir + exeName;
    if (GetFileAttributesW(inRoot.c_str()) != INVALID_FILE_ATTRIBUTES) {
        AppLog(L"ADB", L"Encontrado en root: " + inRoot);
        return inRoot;
    }

    wchar_t pBuf[MAX_PATH] = L"";
    if (SearchPathW(NULL, exeName, NULL, MAX_PATH, pBuf, NULL) > 0) {
        AppLog(L"ADB", L"Encontrado en PATH: " + std::wstring(pBuf));
        return pBuf;
    }

    AppLog(L"ADB", L"NO ENCONTRADO: " + std::wstring(exeName));
    return L"";
}

std::string RunAdb(const std::wstring& adbExe, const std::wstring& args, DWORD timeoutMs) {
    std::wstring cmd = L"\"" + adbExe + L"\" " + args;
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

        while (true) {
            DWORD waitRes = WaitForSingleObject(or_, 50);
            if (waitRes == WAIT_OBJECT_0) {
                if (ReadFile(or_, buf, sizeof(buf), &dwRead, NULL) && dwRead > 0) {
                    out.append(buf, dwRead);
                } else {
                    break;
                }
            }

            DWORD exitCode;
            if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode != STILL_ACTIVE) {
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

bool AdbConnect(const std::wstring& tvIp) {
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return false;
    RunAdb(adb, L"start-server", 10000);
    std::string cRes = RunAdb(adb, L"connect " + tvIp + L":5555", 6000);
    if (cRes.find("connected") == std::string::npos) {
        RunAdb(adb, L"kill-server");
        RunAdb(adb, L"start-server", 10000);
        cRes = RunAdb(adb, L"connect " + tvIp + L":5555", 6000);
    }
    AppLog(L"ADB", L"connect -> " + Utf8ToWide(cRes));
    return cRes.find("connected") != std::string::npos;
}

void AdbWakeup(const std::wstring& tvIp) {
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return;
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent KEYCODE_WAKEUP");
}

void TvKeyeventByAdb(const std::wstring& tvIp, int keyevent) {
    std::wstring adb = FindBinTool(L"adb.exe");
    if (adb.empty()) return;
    AdbConnect(tvIp);
    RunAdb(adb, L"-s " + tvIp + L":5555 shell input keyevent " + std::to_wstring(keyevent), 3000);
}