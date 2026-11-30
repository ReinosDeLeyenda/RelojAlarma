#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <string>
#include <cstdio>
#include <algorithm>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "winmm.lib")

int alarmHour = 8;
int alarmMinute = 0;
bool alarmEnabled = false;
bool alarmRinging = false;
int lastTriggeredMinute = -1;

std::wstring currentFontName = L"Segoe UI";
int soundMode = 0;
std::wstring customWavPath = L"";

HWND hEditH, hEditM, hBtnToggle, hBtnFont, hComboSound, hBtnWav;

#define ID_EDIT_H      101
#define ID_EDIT_M      102
#define ID_BTN_TOGGLE  103
#define ID_BTN_FONT    104
#define ID_COMBO_SOUND 105
#define ID_BTN_WAV     106

void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color) {
    if (fontSize < 8) fontSize = 8;
    HFONT hFont = CreateFontW(
        fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, currentFontName.c_str()
    );
    HFONT hOldFont = (HFONT)SelectObject(hdc, hFont);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);

    DrawTextW(hdc, text.c_str(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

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

void RepositionControls(int width, int height) {
    int barY = height - 42;
    if (barY < 50) barY = 50;

    MoveWindow(hEditH, 20, barY, 38, 28, TRUE);
    MoveWindow(hEditM, 68, barY, 38, 28, TRUE);
    MoveWindow(hBtnToggle, 115, barY, 125, 28, TRUE);
    MoveWindow(hBtnFont, 250, barY, 85, 28, TRUE);
    MoveWindow(hComboSound, 345, barY, 130, 120, TRUE);
    MoveWindow(hBtnWav, 485, barY, 75, 28, TRUE);
}

void PlayAlarmSound() {
    if (soundMode == 0) {
        Beep(1000, 180);
    } else if (soundMode == 1) {
        Beep(800, 120);
        Beep(1200, 150);
    } else if (soundMode == 2 && !customWavPath.empty()) {
        PlaySoundW(customWavPath.c_str(), NULL, SND_FILENAME | SND_ASYNC | SND_NOSTOP);
    } else {
        Beep(1000, 180);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        SetTimer(hwnd, 1, 500, NULL);

        hEditH = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"08",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            20, 360, 38, 28, hwnd, (HMENU)ID_EDIT_H, NULL, NULL);
        SendMessageW(hEditH, EM_SETLIMITTEXT, 2, 0);

        hEditM = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"00",
            WS_VISIBLE | WS_CHILD | ES_NUMBER | ES_CENTER,
            68, 360, 38, 28, hwnd, (HMENU)ID_EDIT_M, NULL, NULL);
        SendMessageW(hEditM, EM_SETLIMITTEXT, 2, 0);

        hBtnToggle = CreateWindowW(L"BUTTON", L"Activar Alarma",
            WS_VISIBLE | WS_CHILD,
            115, 360, 125, 28, hwnd, (HMENU)ID_BTN_TOGGLE, NULL, NULL);

        hBtnFont = CreateWindowW(L"BUTTON", L"Fuente...",
            WS_VISIBLE | WS_CHILD,
            250, 360, 85, 28, hwnd, (HMENU)ID_BTN_FONT, NULL, NULL);

        hComboSound = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST,
            345, 360, 130, 120, hwnd, (HMENU)ID_COMBO_SOUND, NULL, NULL);
        SendMessageW(hComboSound, CB_ADDSTRING, 0, (LPARAM)L"Pitido clásico");
        SendMessageW(hComboSound, CB_ADDSTRING, 0, (LPARAM)L"Tono doble");
        SendMessageW(hComboSound, CB_ADDSTRING, 0, (LPARAM)L"Archivo .WAV");
        SendMessageW(hComboSound, CB_SETCURSEL, 0, 0);

        hBtnWav = CreateWindowW(L"BUTTON", L"Elegir WAV",
            WS_VISIBLE | WS_CHILD,
            485, 360, 75, 28, hwnd, (HMENU)ID_BTN_WAV, NULL, NULL);
        EnableWindow(hBtnWav, FALSE);

        break;
    }

    case WM_SIZE: {
        int width = LOWORD(lParam);
        int height = HIWORD(lParam);
        RepositionControls(width, height);
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == ID_BTN_TOGGLE) {
            if (alarmRinging) {
                alarmRinging = false;
                alarmEnabled = false;
                PlaySoundW(NULL, 0, 0);
                SetWindowTextW(hBtnToggle, L"Activar Alarma");
            } else {
                wchar_t bufH[8] = {}, bufM[8] = {};
                GetWindowTextW(hEditH, bufH, 8);
                GetWindowTextW(hEditM, bufM, 8);

                int h = _wtoi(bufH);
                int m = _wtoi(bufM);

                alarmHour = (std::max)(0, (std::min)(23, h));
                alarmMinute = (std::max)(0, (std::min)(59, m));

                wchar_t fmtH[8], fmtM[8];
                swprintf(fmtH, 8, L"%02d", alarmHour);
                swprintf(fmtM, 8, L"%02d", alarmMinute);
                SetWindowTextW(hEditH, fmtH);
                SetWindowTextW(hEditM, fmtM);

                alarmEnabled = !alarmEnabled;
                SetWindowTextW(hBtnToggle, alarmEnabled ? L"Desactivar" : L"Activar Alarma");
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
            soundMode = (int)SendMessageW(hComboSound, CB_GETCURSEL, 0, 0);
            EnableWindow(hBtnWav, soundMode == 2);
        }
        else if (id == ID_BTN_WAV) {
            OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
            wchar_t fileName[MAX_PATH] = L"";
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Archivos de audio WAV (*.wav)\0*.wav\0";
            ofn.lpstrFile = fileName;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

            if (GetOpenFileNameW(&ofn)) {
                customWavPath = fileName;
            }
        }

        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_TIMER: {
        SYSTEMTIME st;
        GetLocalTime(&st);

        if (alarmEnabled && st.wHour == alarmHour && st.wMinute == alarmMinute && st.wSecond == 0) {
            if (lastTriggeredMinute != st.wMinute) {
                alarmRinging = true;
                lastTriggeredMinute = st.wMinute;
                SetWindowTextW(hBtnToggle, L"PARAR ALARMA");
            }
        }
        if (st.wMinute != alarmMinute) {
            lastTriggeredMinute = -1;
        }

        if (alarmRinging) {
            PlayAlarmSound();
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

        HBRUSH bgBrush = CreateSolidBrush(RGB(18, 18, 22));
        FillRect(memDC, &clientRect, bgBrush);
        DeleteObject(bgBrush);

        SYSTEMTIME st;
        GetLocalTime(&st);

        wchar_t bufH[4], bufM[4], bufS[4];
        swprintf(bufH, 4, L"%02d", st.wHour);
        swprintf(bufM, 4, L"%02d", st.wMinute);
        swprintf(bufS, 4, L"%02d", st.wSecond);

        COLORREF panelColor = alarmRinging ? RGB(140, 30, 30) : RGB(30, 32, 40);
        COLORREF borderColor = alarmRinging ? RGB(255, 80, 80) : RGB(70, 130, 180);

        int margin = 20;
        int gap = 15;
        int bottomBarHeight = 55;
        int usableH = H - margin - bottomBarHeight;
        if (usableH < 100) usableH = 100;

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

        RECT rectColon = { 57, H - 42, 69, H - 14 };
        DrawCenteredText(memDC, rectColon, L":", 20, RGB(220, 220, 220));

        if (W > 650) {
            RECT rectStatus = { 570, H - 42, W - 20, H - 14 };
            wchar_t statusText[64];
            swprintf(statusText, 64, L"Alarma: %02d:%02d (%s)", alarmHour, alarmMinute, alarmEnabled ? L"ACTIVA" : L"OFF");
            DrawCenteredText(memDC, rectStatus, statusText, 16, alarmEnabled ? RGB(80, 220, 120) : RGB(140, 140, 140));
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
        mmi->ptMinTrackSize.y = 320;
        return 0;
    }

    case WM_DESTROY:
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    const wchar_t CLASS_NAME[] = L"DigitalClockWindowClass";

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    RegisterClassW(&wc);

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT wr = { 0, 0, 680, 420 };
    AdjustWindowRect(&wr, style, FALSE);

    HWND hwnd = CreateWindowExW(
        0, CLASS_NAME, L"Reloj y Alarma Digital", style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hInstance, NULL
    );

    if (hwnd == NULL) return 0;

    ShowWindow(hwnd, nCmdShow);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}
