#pragma once
#include <windows.h>
#include <string>

std::wstring FindBinTool(const wchar_t* exeName);
std::string RunAdb(const std::wstring& adbExe, const std::wstring& args, DWORD timeoutMs = 1800);
bool AdbConnect(const std::wstring& tvIp);
void AdbWakeup(const std::wstring& tvIp);
void TvKeyeventByAdb(const std::wstring& tvIp, int keyevent);