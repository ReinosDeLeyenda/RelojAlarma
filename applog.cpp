#include "applog.h"
#include "paths.h"
#include "strutil.h"
#include <windows.h>
#include <cstdio>
#include <mutex>

extern bool optDebugLogs;

static std::mutex g_logMtx;

static void AppLogInternal(const std::wstring& tag, const std::wstring& msg, bool force) {
    if (!force && !optDebugLogs) return;
    std::lock_guard<std::mutex> lk(g_logMtx);
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, GetExeDirFile(L"startup.log").c_str(), L"a, ccs=UTF-8") != 0 || !fp) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fwprintf(fp, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [%s] %s\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        tag.c_str(), msg.c_str());
    fclose(fp);
}

void AppLog(const std::wstring& tag, const std::wstring& msg) { AppLogInternal(tag, msg, false); }
void AppLog(const std::wstring& tag, const std::string& msg) { AppLogInternal(tag, Utf8ToWide(msg), false); }
void AppLog(const std::wstring& tag, const char* msg) { AppLogInternal(tag, Utf8ToWide(msg ? msg : ""), false); }
void AppLog(const std::wstring& tag, const wchar_t* msg) { AppLogInternal(tag, msg ? msg : L"", false); }
void AppLogForce(const std::wstring& tag, const std::wstring& msg) { AppLogInternal(tag, msg, true); }