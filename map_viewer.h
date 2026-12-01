#pragma once
#include <windows.h>
#include <string>

void RegisterMapViewerClass(HINSTANCE hInstance);
void ShowMapWebView(HWND parent, const std::wstring& url, int alarmIndex = -1, bool isPharmacySearch = false);