#include "options_window.h"
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#include "group_editor.h"
#include "map_viewer.h"
#include <windows.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#include <commdlg.h>
#include <string>
#include <cstdio>
#include <algorithm>
#include "alarm_manager.h"
#include "audio_ui.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comdlg32.lib")

const ULONGLONG MAX_ALARM_DURATION_MS = 5ULL * 60ULL * 1000ULL;

int activeRingingIndex = -1;
std::wstring activeAlertText = L"";
ULONGLONG activeMaxDurationMs = MAX_ALARM_DURATION_MS;

int ringTicks = 0;
ULONGLONG alarmStartTime = 0;
ULONGLONG testStartTime = 0;
int lastTriggeredMinute = -1;
int lastTriggeredHour = -1;
bool isTestingSound = false;

HWND hMainWnd = NULL;
#define WM_TRAYICON     (WM_USER + 50)
#define ID_TRAY_ICON    1001
#define ID_TRAY_OPEN    1002
#define ID_TRAY_EXIT    1003

NOTIFYICONDATAW nid = {};
bool trayAdded = false;

void AddTrayIcon(HWND hwnd) {
    if (trayAdded) return;
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    HICON hPill = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(101));
    nid.hIcon = hPill ? hPill : LoadIcon(NULL, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"Reloj y Alarma Digital");
    Shell_NotifyIconW(NIM_ADD, &nid);
    trayAdded = true;
}

void RemoveTrayIcon() {
    if (!trayAdded) return;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayAdded = false;
}

void RestoreFromTray(HWND hwnd) {
    if (IsIconic(hwnd) || !IsWindowVisible(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    SetForegroundWindow(hwnd);
}

void BringAlarmToFrontMaximized(HWND hwnd) {
    ShowWindow(hwnd, SW_MAXIMIZE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
}

void ClearAlarmTopMost(HWND hwnd) {
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
HWND hBtnManage, hBtnFont, hComboSound, hBtnAudio, hBtnTest, hBtnOptions, hBtnStopBig, hBtnRouteBig;

#define ID_BTN_MANAGE   101
#define ID_BTN_FONT     102
#define ID_COMBO_SOUND  103
#define ID_BTN_AUDIO    104
#define ID_BTN_TEST     105
#define ID_BTN_STOPBIG  106
#define ID_BTN_ROUTEBIG 107
#define ID_BTN_OPTIONS  108

void TriggerTestAlarm(int alarmIndex) {
    if (alarmIndex < 0 || alarmIndex >= (int)alarms.size()) return;
    isTestingSound = false;
    activeRingingIndex = alarmIndex;

    wchar_t buf[512] = {};
    if (alarms[ alarmIndex ].type == 1) {
        swprintf(buf, 512, L"Cita en %s a las %02d:%02d\n%s",
            alarms[ alarmIndex ].destination.c_str(), alarms[ alarmIndex ].hour, alarms[ alarmIndex ].minute, alarms[ alarmIndex ].message.c_str());
    } else {
        swprintf(buf, 512, L"%02d:%02d\n%s",
            alarms[ alarmIndex ].hour, alarms[ alarmIndex ].minute, alarms[ alarmIndex ].message.c_str());
    }

    activeAlertText = buf;
    activeMaxDurationMs = 5ULL * 60ULL * 1000ULL;
    ringTicks = 0;
    alarmStartTime = GetTickCount64();

    BringAlarmToFrontMaximized(hMainWnd);
    ShowWindow(hBtnStopBig, SW_SHOW);
    if (alarms[ alarmIndex ].type == 1) ShowWindow(hBtnRouteBig, SW_SHOW);
    if (soundMode == 2 && !customAudioPath.empty()) StartCustomAudio();
    InvalidateRect(hMainWnd, NULL, FALSE);
}
void RepositionMainControls(int width, int height) {
    int barY = height - 42;
    if (barY < 50) barY = 50;

    MoveWindow(hBtnManage, 18, barY, 105, 28, TRUE);
    MoveWindow(hBtnFont, 130, barY, 78, 28, TRUE);
    MoveWindow(hComboSound, 215, barY, 165, 120, TRUE);
    MoveWindow(hBtnAudio, 387, barY, 68, 28, TRUE);
    MoveWindow(hBtnOptions, 462, barY, 88, 28, TRUE);

    int totalW = (std::min)(620, width - 40);
    int gap = 15;
    int btnW = (totalW - gap) / 2;
    int startX = (width - totalW) / 2;
    int btnY = height - 65 - 55;

    MoveWindow(hBtnStopBig, startX, btnY, btnW, 60, TRUE);
    MoveWindow(hBtnRouteBig, startX + btnW + gap, btnY, btnW, 60, TRUE);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        SetTimer(hwnd, 1, 500, NULL);
        AddTrayIcon(hwnd);
        LoadConfigAndAlarms();

        hBtnManage = CreateWindowW(L"BUTTON", L"Alarmas...",
            WS_VISIBLE | WS_CHILD, 20, 360, 115, 28, hwnd, (HMENU)ID_BTN_MANAGE, NULL, NULL);

        hBtnFont = CreateWindowW(L"BUTTON", L"Fuente...",
            WS_VISIBLE | WS_CHILD, 143, 360, 80, 28, hwnd, (HMENU)ID_BTN_FONT, NULL, NULL);

        hComboSound = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST,
            231, 360, 165, 120, hwnd, (HMENU)ID_COMBO_SOUND, NULL, NULL);
        SendMessageW(hComboSound, CB_ADDSTRING, 0, (LPARAM)L"Progresivo ascendente");
        SendMessageW(hComboSound, CB_ADDSTRING, 0, (LPARAM)L"Pitido cl\u00E1sico");
        SendMessageW(hComboSound, CB_ADDSTRING, 0, (LPARAM)L"MP3 / WAV");
        SendMessageW(hComboSound, CB_SETCURSEL, 0, 0);

        hBtnAudio = CreateWindowW(L"BUTTON", L"Archivo",
            WS_VISIBLE | WS_CHILD, 404, 360, 70, 28, hwnd, (HMENU)ID_BTN_AUDIO, NULL, NULL);
        EnableWindow(hBtnAudio, FALSE);

        hBtnTest = NULL;

        hBtnOptions = CreateWindowW(L"BUTTON", L"Opciones...",
            WS_VISIBLE | WS_CHILD, 490, 360, 82, 28, hwnd, (HMENU)ID_BTN_OPTIONS, NULL, NULL);

        HFONT hBtnFontBig = CreateFontW(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        hBtnStopBig = CreateWindowW(L"BUTTON", L"DETENER ALARMA",
            WS_CHILD, 40, 260, 280, 60, hwnd, (HMENU)ID_BTN_STOPBIG, NULL, NULL);
        SendMessageW(hBtnStopBig, WM_SETFONT, (WPARAM)hBtnFontBig, TRUE);

        hBtnRouteBig = CreateWindowW(L"BUTTON", L"VER RUTA BUS",
            WS_CHILD, 340, 260, 280, 60, hwnd, (HMENU)ID_BTN_ROUTEBIG, NULL, NULL);
        SendMessageW(hBtnRouteBig, WM_SETFONT, (WPARAM)hBtnFontBig, TRUE);

        break;
    }

    case WM_SIZE: {
        if (wParam == SIZE_MINIMIZED) {
            if (optMinimizeToTray) {
                ShowWindow(hwnd, SW_HIDE);
            }
            break;
        }
        RepositionMainControls(LOWORD(lParam), HIWORD(lParam));
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_CLOSE: {
        if (optMinimizeToTray) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        RemoveTrayIcon();
        DestroyWindow(hwnd);
        return 0;
    }

    case WM_TRAYICON: {
        if (lParam == WM_LBUTTONDBLCLK) {
            BringAlarmToFrontMaximized(hwnd);
        } else if (lParam == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            HMENU hMenu = CreatePopupMenu();
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_OPEN, L"Abrir Reloj");
            AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_EXIT, L"Salir del programa");
            SetForegroundWindow(hwnd);
            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(hMenu);
            if (cmd == ID_TRAY_OPEN) {
                BringAlarmToFrontMaximized(hwnd);
            } else if (cmd == ID_TRAY_EXIT) {
                RemoveTrayIcon();
                DestroyWindow(hwnd);
            }
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == ID_BTN_OPTIONS) {
            OpenOptionsWindow(hwnd);
        }
        else if (id == ID_BTN_MANAGE) {
            OpenAlarmManagerWindow(hwnd);
        }
        else if (id == ID_BTN_STOPBIG) {
            activeRingingIndex = -1;
            ringTicks = 0;
            StopCustomAudio();
            ShowWindow(hBtnStopBig, SW_HIDE);
            ShowWindow(hBtnRouteBig, SW_HIDE);
            ClearAlarmTopMost(hwnd);
        }
        else if (id == ID_BTN_ROUTEBIG) {
            if (activeRingingIndex >= 0 && activeRingingIndex < (int)alarms.size()) {
                OpenGoogleMapsTransitRoute(alarms[ activeRingingIndex ].message);
            }
        }
        else if (id == ID_BTN_FONT) {
            CHOOSEFONTW cf = { sizeof(CHOOSEFONTW) };
            LOGFONTW lf = {};
            wcscpy_s(lf.lfFaceName, currentFontName.c_str());
            cf.hwndOwner = hwnd;
            cf.lpLogFont = &lf;
            cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
            if (ChooseFontW(&cf)) {
                currentFontName = lf.lfFaceName;
            }
        }
        else if (id == ID_COMBO_SOUND && code == CBN_SELCHANGE) {
            if (isTestingSound) {
                isTestingSound = false;
                ringTicks = 0;
                StopCustomAudio();
                SetWindowTextW(hBtnTest, L"Probar");
            }
            soundMode = (int)SendMessageW(hComboSound, CB_GETCURSEL, 0, 0);
            EnableWindow(hBtnAudio, soundMode == 2);
        }
        else if (id == ID_BTN_AUDIO) {
            OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
            wchar_t fileName[ MAX_PATH ] = L"";
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Audio (MP3, WAV)\0*.mp3;*.wav\0Todos los archivos\0*.*\0";
            ofn.lpstrFile = fileName;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                customAudioPath = fileName;
                if (isTestingSound) StartCustomAudio();
            }
        }
        else if (id == ID_BTN_TEST) {
            if (isTestingSound) {
                isTestingSound = false;
                ringTicks = 0;
                StopCustomAudio();
                SetWindowTextW(hBtnTest, L"Probar");
            } else {
                isTestingSound = true;
                ringTicks = 0;
                testStartTime = GetTickCount64();
                SetWindowTextW(hBtnTest, L"Parar");
                if (soundMode == 2 && !customAudioPath.empty()) StartCustomAudio();
                else PlayAlarmStep(ringTicks++);
            }
        }

        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_TIMER: {
        SYSTEMTIME st;
        GetLocalTime(&st);

        if (activeRingingIndex == -1 && st.wSecond == 0) {
            if (lastTriggeredHour != st.wHour || lastTriggeredMinute != st.wMinute) {
                int nowMins = st.wHour * 60 + st.wMinute;

                for (size_t i = 0; i < alarms.size(); ++i) {
                    if (!alarms[ i ].enabled) continue;

                    int alarmMins = alarms[ i ].hour * 60 + alarms[ i ].minute;
                    int diff = (alarmMins - nowMins + 1440) % 1440;

                    bool trigger = false;
                    wchar_t buf[ 512 ] = {};
                    ULONGLONG duration = MAX_ALARM_DURATION_MS;

                    if ((alarms[ i ].type == 0 || alarms[ i ].type == 2) && diff == 0) {
                        trigger = true;
                        swprintf(buf, 512, L"%02d:%02d\n%s", alarms[ i ].hour, alarms[ i ].minute, alarms[ i ].message.c_str());
                        duration = 5ULL * 60ULL * 1000ULL;
                    }
                    else if (alarms[ i ].type == 1) {
                        if (diff == 60) {
                            trigger = true;
                            swprintf(buf, 512, L"Cita en %s a las %02d:%02d", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        } else if (diff == 45) {
                            trigger = true;
                            swprintf(buf, 512, L"Tendr\u00EDas que prepararte\n(Cita en %s a las %02d:%02d)", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        } else if (diff == 30) {
                            trigger = true;
                            swprintf(buf, 512, L"Ve saliendo\n(Cita en %s a las %02d:%02d)", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        }
                    }
                    else if (alarms[ i ].type == 2) {
                        if (diff == 120) {
                            trigger = true;
                            swprintf(buf, 512, L"Cita en %s a las %02d:%02d", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        } else if (diff == 105) {
                            trigger = true;
                            swprintf(buf, 512, L"Tendr\u00EDas que prepararte\n(Cita en %s a las %02d:%02d)", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        } else if (diff == 90) {
                            trigger = true;
                            swprintf(buf, 512, L"Ve saliendo\n(Cita en %s a las %02d:%02d)", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        }
                    }

                    if (trigger) {
                        if (isTestingSound) {
                            isTestingSound = false;
                            SetWindowTextW(hBtnTest, L"Probar");
                        }
                        activeRingingIndex = (int)i;
                        activeAlertText = buf;
                        activeMaxDurationMs = duration;
                        ringTicks = 0;
                        alarmStartTime = GetTickCount64();
                        lastTriggeredHour = st.wHour;
                        lastTriggeredMinute = st.wMinute;
                        BringAlarmToFrontMaximized(hwnd);
                        ShowWindow(hBtnStopBig, SW_SHOW);
                        if (alarms[ i ].type == 1) ShowWindow(hBtnRouteBig, SW_SHOW);
                        if (soundMode == 2 && !customAudioPath.empty()) StartCustomAudio();
                        break;
                    }
                }
            }
        }

        if (activeRingingIndex != -1 && (GetTickCount64() - alarmStartTime >= activeMaxDurationMs)) {
            activeRingingIndex = -1;
            ringTicks = 0;
            StopCustomAudio();
            ShowWindow(hBtnStopBig, SW_HIDE);
            ShowWindow(hBtnRouteBig, SW_HIDE);
            ClearAlarmTopMost(hwnd);
        }

        if (isTestingSound && (GetTickCount64() - testStartTime >= MAX_ALARM_DURATION_MS)) {
            isTestingSound = false;
            ringTicks = 0;
            StopCustomAudio();
            SetWindowTextW(hBtnTest, L"Probar");
        }

        if (activeRingingIndex != -1 || isTestingSound) {
            PlayAlarmStep(ringTicks++);
        }

        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT clientRect;
        GetClientRect(hwnd, &clientRect);
        int W = clientRect.right;
        int H = clientRect.bottom;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBitmap = CreateCompatibleBitmap(hdc, W, H);
        HBITMAP oldBitmap = (HBITMAP)SelectObject(memDC, memBitmap);

        bool isRinging = (activeRingingIndex >= 0 && activeRingingIndex < (int)alarms.size());

        HBRUSH bgBrush = CreateSolidBrush(isRinging ? RGB(150, 15, 15) : RGB(18, 18, 22));
        FillRect(memDC, &clientRect, bgBrush);
        DeleteObject(bgBrush);

        int margin = 20;
        int bottomBarHeight = 55;
        int usableH = H - margin - bottomBarHeight;
        if (usableH < 100) usableH = 100;

        if (isRinging) {
            RECT alertBox = { margin, margin, W - margin, usableH - 75 };
            DrawBox(memDC, alertBox, RGB(180, 20, 20), RGB(255, 230, 80));

            const auto& groups = alarms[ activeRingingIndex ].medGroups;
            if (groups.empty()) {
                RECT textArea = { alertBox.left + 20, alertBox.top + 15, alertBox.right - 20, alertBox.bottom - 15 };
                int alertFontSize = (std::max)(32, (std::min)(usableH / 6, W / 13));
                DrawCenteredText(memDC, textArea, activeAlertText, alertFontSize, RGB(255, 255, 255), true);
            } else {
                int boxH = alertBox.bottom - alertBox.top;
                int textH = (int)(boxH * 0.30);
                RECT textArea = { alertBox.left + 15, alertBox.top + 8, alertBox.right - 15, alertBox.top + textH };
                int alertFontSize = (std::max)(24, (std::min)(textH / 2, W / 16));
                DrawCenteredText(memDC, textArea, activeAlertText, alertFontSize, RGB(255, 255, 255), true);

                int areaTop = alertBox.top + textH + 6;
                int areaBottom = alertBox.bottom - 10;
                int availH = areaBottom - areaTop;
                int count = (int)groups.size();
                int gapCol = 14;
                int totalW = (alertBox.right - alertBox.left - 24) - gapCol * (count - 1);
                int colW = totalW / count;

                if (availH > 40 && colW > 40) {
                    Gdiplus::Graphics graphics(memDC);
                    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

                    auto drawFit = [&](const std::wstring& path, int rx, int ry, int rw, int rh) {
                        if (path.empty() || rw <= 10 || rh <= 10) return;
                        Gdiplus::Image img(path.c_str());
                        if (img.GetLastStatus() == Gdiplus::Ok && img.GetWidth() > 0 && img.GetHeight() > 0) {
                            double sc = (std::min)((double)rw / img.GetWidth(), (double)rh / img.GetHeight());
                            int dw = (int)(img.GetWidth() * sc);
                            int dh = (int)(img.GetHeight() * sc);
                            graphics.DrawImage(&img, rx + (rw - dw) / 2, ry + (rh - dh) / 2, dw, dh);
                        }
                    };

                    for (int gIdx = 0; gIdx < count; ++gIdx) {
                        int colX = alertBox.left + 12 + gIdx * (colW + gapCol);
                        RECT colBox = { colX, areaTop, colX + colW, areaBottom };
                        DrawBox(memDC, colBox, RGB(140, 15, 15), RGB(255, 210, 100));

                        int topOffset = areaTop + 6;
                        if (!groups[ gIdx ].name.empty()) {
                            RECT titleR = { colX + 6, topOffset, colX + colW - 6, topOffset + 48 };
                            DrawCenteredText(memDC, titleR, groups[ gIdx ].name, 36, RGB(255, 245, 100), false);
                            topOffset += 52;
                        }

                        const auto& pList = groups[ gIdx ].photos;
                        int pCount = (int)pList.size();
                        if (pCount > 0) {
                            int innerW = colW - 12;
                            int innerH = (areaBottom - 6) - topOffset - 6 * (pCount - 1);
                            int slotH = (std::max)(20, innerH / pCount);
                            for (int p = 0; p < pCount; ++p) {
                                drawFit(pList[ p ], colX + 6, topOffset + p * (slotH + 6), innerW, slotH);
                            }
                        }
                    }
                }
            }
        } else {
            SYSTEMTIME st;
            GetLocalTime(&st);

            wchar_t bufH[ 4 ], bufM[ 4 ], bufS[ 4 ];
            swprintf(bufH, 4, L"%02d", st.wHour);
            swprintf(bufM, 4, L"%02d", st.wMinute);
            swprintf(bufS, 4, L"%02d", st.wSecond);

            COLORREF panelColor = RGB(30, 32, 40);
            COLORREF borderColor = RGB(70, 130, 180);

            int gap = 15;
            int leftW = (int)((W - 2 * margin - gap) * 0.55);
            int rightX = margin + leftW + gap;
            int rightW = W - margin - rightX;

            int topRightH = (int)((usableH - gap) * 0.62);
            int bottomRightY = margin + topRightH + gap;

            RECT rectHora = { margin, margin, margin + leftW, margin + usableH };
            RECT rectMin  = { rightX, margin, rightX + rightW, margin + topRightH };
            RECT rectSeg  = { rightX, bottomRightY, rightX + rightW, margin + usableH };

            DrawBox(memDC, rectHora, panelColor, borderColor);
            DrawBox(memDC, rectMin, panelColor, borderColor);
            DrawBox(memDC, rectSeg, panelColor, borderColor);

            int fontH = (std::min)((int)(usableH * 0.65), (int)(leftW * 0.65));
            int fontM = (std::min)((int)(topRightH * 0.65), (int)(rightW * 0.55));
            int fontS = (std::min)((int)((usableH - topRightH - gap) * 0.65), (int)(rightW * 0.45));

            DrawCenteredText(memDC, rectHora, bufH, fontH, RGB(240, 240, 245));
            DrawCenteredText(memDC, rectMin, bufM, fontM, RGB(100, 200, 255));
            DrawCenteredText(memDC, rectSeg, bufS, fontS, RGB(160, 170, 185));
        }

        if (W > 680) {
            int activeCount = 0;
            for (const auto& a : alarms) if (a.enabled) activeCount++;
            RECT rectStatus = { 560, H - 42, W - 20, H - 14 };
            wchar_t statusText[ 64 ];
            swprintf(statusText, 64, L"Alarmas activas: %d", activeCount);
            DrawCenteredText(memDC, rectStatus, statusText, 16, activeCount > 0 ? RGB(80, 220, 120) : RGB(140, 140, 140));
        }

        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);

        SelectObject(memDC, oldBitmap);
        DeleteObject(memBitmap);
        DeleteDC(memDC);

        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 600;
        mmi->ptMinTrackSize.y = 340;
        return 0;
    }

    case WM_DESTROY:
        RemoveTrayIcon();
        StopCustomAudio();
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"DigitalClockWindowClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);

    
    RegisterAlarmManagerClass(hInstance);
    RegisterGroupEditorClass(hInstance);
    RegisterOptionsClass(hInstance);
    LoadOptionsFromFile();
    RegisterMapViewerClass(hInstance);

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT wr = { 0, 0, 740, 430 };
    AdjustWindowRect(&wr, style, FALSE);

    hMainWnd = CreateWindowExW(
        0, L"DigitalClockWindowClass", L"Reloj y Alarma Digital", style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hInstance, NULL
    );

    if (hMainWnd == NULL) return 0;

    ShowWindow(hMainWnd, optStartMinimized ? SW_HIDE : nCmdShow);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}
