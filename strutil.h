#pragma once
#include <string>

// Conversiones UTF-8 <-> Wide
std::string  WideToUtf8(const std::wstring& w);
std::wstring Utf8ToWide(const std::string& s);

// Trim de espacios, tabs, CR y LF
std::wstring Trim(const std::wstring& s);

// URL-encode. Si formMode=true, los espacios se codifican como '+'
// (application/x-www-form-urlencoded). Si formMode=false, como '%20'
// (query string normal).
std::wstring UrlEncode(const std::wstring& s, bool formMode = false);