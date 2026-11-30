#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <string>
#include <cstdio>
#include <algorithm>
#include "alarm_manager.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "winmm.lib")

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
std::wstring currentFontName = L"Segoe UI";
int soundMode = 0;
std::wstring customAudioPath = L"";

HWND hMainWnd = NULL;
HWND hBtnManage, hBtnFont, hComboSound, hBtnAudio, hBtnTest, hBtnStopBig;

#define ID_BTN_MANAGE  101
#define ID_BTN_FONT    102
#define ID_COMBO_SOUND 103
#define ID_BTN_AUDIO   104
#define ID_BTN_TEST    105
#define ID_BTN_STOPBIG 106

void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color, bool multiline = false) {
    if (fontSize < 8) fontSize = 8;
    HFONT hFont = CreateFontW(
        fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, currentFontName.c_str()
    );
    HFONT hOldFont = (HFONT)SelectObject(hdc, hFont);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);

    if (multiline) {
        RECT calcRect = rect;
        int textH = DrawTextW(hdc, text.c_str(), -1, &calcRect, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
        int boxH = rect.bottom - rect.top;
        if (textH < boxH) {
            rect.top += (boxH - textH) / 2;
        }
        DrawTextW(hdc, text.c_str(), -1, &rect, DT_CENTER | DT_WORDBREAK);
    } else {
        DrawTextW(hdc, text.c_str(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(hdc, hOldFont);
    DeleteObject(hFont);
}

void DrawBox(HDC hdc, RECT rect, COLORREF bgColor, COLORREF borderColor) {
    HBRUSH hBrush = CreateSolidBrush(bgColor);
    HPEN hPen = CreatePen(PS_SOLID, 2, borderColor);
    HBRUSH hOldBrush = (HBRUSH)SelectObject(hdc, hBrush);
    HPEN hOldPen = (HPEN)SelectObject(hdc, hPen);

    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);

    SelectObject(hdc, hOldBrush);
    SelectObject(hdc, hOldPen);
    DeleteObject(hBrush);
    DeleteObject(hPen);
}

void StopCustomAudio() {
    mciSendStringW(L"stop alarm_audio", NULL, 0, NULL);
    mciSendStringW(L"close alarm_audio", NULL, 0, NULL);
}

void StartCustomAudio() {
    if (customAudioPath.empty()) return;
    StopCustomAudio();
    std::wstring openCmd = L"open \"" + customAudioPath + L"\" alias alarm_audio";
    if (mciSendStringW(openCmd.c_str(), NULL, 0, NULL) == 0) {
        mciSendStringW(L"play alarm_audio repeat", NULL, 0, NULL);
    }
}

void PlayAlarmStep(int tick) {
    if (soundMode == 0) {
        int cycle = (tick / 24) % 4;
        int step = tick % 24;

        int baseFreqs[ 4 ] = { 420, 580, 740, 500 };
        int freq = (std::min)(2100, baseFreqs[ cycle ] + step * 55);
        int dur = (std::max)(65, 190 - step * 4);

        if (cycle == 0) {
            Beep(freq, dur);
            if (step > 12) { Sleep(35); Beep(freq + 180, dur); }
        } else if (cycle == 1) {
            Beep(freq, dur);
            Sleep(30);
            Beep(freq + 250, dur);
        } else if (cycle == 2) {
            Beep(freq, dur);
            Sleep(25);
            Beep(freq + 150, dur);
            Sleep(25);
            Beep(freq + 320, dur);
        } else {
            Beep(freq, dur);
            Sleep(30);
            Beep((std::max)(350, freq - 220), dur);
            Sleep(30);
            Beep(freq + 280, dur);
        }
    } else if (soundMode == 1) {
        Beep(1000, 180);
    } else if (soundMode == 2 && customAudioPath.empty()) {
        Beep(1000, 180);
    }
}

void RepositionMainControls(int width, int height) {
    int barY = height - 42;
    if (barY < 50) barY = 50;

    MoveWindow(hBtnManage, 20, barY, 115, 28, TRUE);
    MoveWindow(hBtnFont, 143, barY, 80, 28, TRUE);
    MoveWindow(hComboSound, 231, barY, 165, 120, TRUE);
    MoveWindow(hBtnAudio, 404, barY, 70, 28, TRUE);
    MoveWindow(hBtnTest, 482, barY, 70, 28, TRUE);

    int stopW = (std::min)(420, width - 60);
    int stopH = 65;
    MoveWindow(hBtnStopBig, (width - stopW) / 2, height - stopH - 60, stopW, stopH, TRUE);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        SetTimer(hwnd, 1, 500, NULL);
        LoadAlarmsFromFile();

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

        hBtnTest = CreateWindowW(L"BUTTON", L"Probar",
            WS_VISIBLE | WS_CHILD, 482, 360, 70, 28, hwnd, (HMENU)ID_BTN_TEST, NULL, NULL);

        hBtnStopBig = CreateWindowW(L"BUTTON", L"DETENER ALARMA",
            WS_CHILD, 150, 260, 320, 65, hwnd, (HMENU)ID_BTN_STOPBIG, NULL, NULL);
        HFONT hBtnFontBig = CreateFontW(26, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        SendMessageW(hBtnStopBig, WM_SETFONT, (WPARAM)hBtnFontBig, TRUE);

        break;
    }

    case WM_SIZE: {
        RepositionMainControls(LOWORD(lParam), HIWORD(lParam));
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == ID_BTN_MANAGE) {
            OpenAlarmManagerWindow(hwnd);
        }
        else if (id == ID_BTN_STOPBIG) {
            activeRingingIndex = -1;
            ringTicks = 0;
            StopCustomAudio();
            ShowWindow(hBtnStopBig, SW_HIDE);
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

                    if (alarms[ i ].type == 0 && diff == 0) {
                        trigger = true;
                        swprintf(buf, 512, L"%02d:%02d\n%s", alarms[ i ].hour, alarms[ i ].minute, alarms[ i ].message.c_str());
                        duration = 5ULL * 60ULL * 1000ULL;
                    }
                    else if (alarms[ i ].type == 1) { // Cita cerca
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
                    else if (alarms[ i ].type == 2) { // Cita lejos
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
                        ShowWindow(hBtnStopBig, SW_SHOW);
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

            RECT textArea = { alertBox.left + 20, alertBox.top + 15, alertBox.right - 20, alertBox.bottom - 15 };
            int alertFontSize = (std::max)(32, (std::min)(usableH / 6, W / 13));
            DrawCenteredText(memDC, textArea, activeAlertText, alertFontSize, RGB(255, 255, 255), true);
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
        StopCustomAudio();
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"DigitalClockWindowClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassW(&wc);

    RegisterAlarmManagerClass(hInstance);

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT wr = { 0, 0, 740, 430 };
    AdjustWindowRect(&wr, style, FALSE);

    hMainWnd = CreateWindowExW(
        0, L"DigitalClockWindowClass", L"Reloj y Alarma Digital", style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hInstance, NULL
    );

    if (hMainWnd == NULL) return 0;

    ShowWindow(hMainWnd, nCmdShow);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}
