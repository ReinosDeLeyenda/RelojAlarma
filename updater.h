#pragma once
#include <windows.h>
#include <string>

#define APP_VERSION L"2.5.0"
extern std::wstring optGithubRepo;
void CheckGitHubUpdatesAsync(HWND parentWnd, bool silentIfUpToDate);
