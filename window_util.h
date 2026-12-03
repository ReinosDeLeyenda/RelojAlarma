#pragma once
#include <windows.h>

void BringWindowToFront(HWND hwnd, bool topmost = true);
HWND ShowSingletonTopmostWindow(HWND& hwnd,
                                const wchar_t* className,
                                const wchar_t* title,
                                int x, int y, int w, int h,
                                DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                DWORD exStyle = WS_EX_DLGMODALFRAME);