#include "window_util.h"

void BringWindowToFront(HWND hwnd, bool topmost) {
    if (!hwnd || !IsWindow(hwnd)) return;
    if (topmost) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }
    ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}

HWND ShowSingletonTopmostWindow(HWND& hwnd,
                                const wchar_t* className,
                                const wchar_t* title,
                                int x, int y, int w, int h,
                                DWORD style,
                                DWORD exStyle) {
    if (hwnd && IsWindow(hwnd)) {
        BringWindowToFront(hwnd, true);
        return hwnd;
    }
    hwnd = CreateWindowExW(exStyle, className, title, style,
                           x, y, w, h,
                           NULL, NULL, GetModuleHandle(NULL), NULL);
    if (hwnd && IsWindow(hwnd)) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
    }
    return hwnd;
}