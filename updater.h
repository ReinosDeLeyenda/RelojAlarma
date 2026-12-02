#pragma once
#include <windows.h>
#include <string>

extern std::wstring optGithubRepo;
std::wstring GetCurrentExeVersion();
void CheckGitHubUpdatesAsync(HWND parentWnd, bool silentIfUpToDate);
