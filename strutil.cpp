#include "strutil.h"
#include <windows.h>
#include <vector>
#include <cstdio>

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, NULL, 0, NULL, NULL);
    if (n <= 0) return "";
    std::vector<char> buf(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, buf.data(), n, NULL, NULL);
    return std::string(buf.data());
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, NULL, 0);
    if (n <= 0) return L"";
    std::vector<wchar_t> buf(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, buf.data(), n);
    return std::wstring(buf.data());
}

std::wstring Trim(const std::wstring& s) {
    size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return L"";
    size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::wstring UrlEncode(const std::wstring& s, bool formMode) {
    std::string utf8 = WideToUtf8(s);
    std::wstring encoded;
    wchar_t hexBuf[8] = {};
    for (unsigned char c : utf8) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += (wchar_t)c;
        } else if (c == ' ' && formMode) {
            encoded += L'+';
        } else {
            swprintf(hexBuf, 8, L"%%%02X", c);
            encoded += hexBuf;
        }
    }
    return encoded;
}