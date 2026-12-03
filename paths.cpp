#include "paths.h"
#include <vector>

std::wstring GetExeDir() {
    wchar_t exePath[MAX_PATH] = L"";
    DWORD n = GetModuleFileNameW(NULL, exePath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    std::wstring p(exePath, n);
    size_t pos = p.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? p.substr(0, pos + 1) : L"";
}

std::wstring GetExeFile() {
    wchar_t exePath[MAX_PATH] = L"";
    DWORD n = GetModuleFileNameW(NULL, exePath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    return std::wstring(exePath, n);
}

std::wstring GetExeDirFile(const std::wstring& fileName) {
    return GetExeDir() + fileName;
}

std::wstring GetImagesFolder() {
    std::wstring folder = GetExeDir() + L"imagenes";
    CreateDirectoryW(folder.c_str(), NULL);
    return folder;
}

std::wstring ResolveRelativePath(const std::wstring& path) {
    if (path.empty()) return L"";
    if (path.find(L':') != std::wstring::npos) return path;
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') return path;
    return GetExeDir() + path;
}