#pragma once
#include <windows.h>
#include <string>

void SaveAllToJsonFile(const std::wstring& customPath = L"");
bool LoadAllFromJsonFile(const std::wstring& customPath = L"");
std::wstring GetDefaultJsonPath();
