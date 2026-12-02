#pragma once
#include <windows.h>

extern bool optStartMinimized;
extern bool optMinimizeToTray;

void LoadOptionsFromFile();
bool IsAutoStartEnabled();
void SetAutoStartEnabled(bool enable);
void RegisterOptionsClass(HINSTANCE hInstance);
void OpenOptionsWindow(HWND parent);
