#include <windows.h>
#include <string>
#include <cstdio>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// Variables globales de la alarma
int alarmHour = 8;
int alarmMinute = 0;
bool alarmEnabled = false;
bool alarmRinging = false;
int lastTriggeredMinute = -1;

// IDs de controles
#define ID_BTN_H_UP   101
#define ID_BTN_H_DOWN 102
#define ID_BTN_M_UP   103
#define ID_BTN_M_DOWN 104
#define ID_BTN_TOGGLE 105

void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color) {
    HFONT hFont = CreateFontW(
        fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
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

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        // Timer cada 500ms para refrescar reloj y comprobar alarma
        SetTimer(hwnd, 1, 500, NULL);

        // Botones de control de alarma
        CreateWindowW(L"BUTTON", L"H +", WS_VISIBLE | WS_CHILD, 20, 360, 50, 30, hwnd, (HMENU)ID_BTN_H_UP, NULL, NULL);
        CreateWindowW(L"BUTTON", L"H -", WS_VISIBLE | WS_CHILD, 75, 360, 50, 30, hwnd, (HMENU)ID_BTN_H_DOWN, NULL, NULL);
        CreateWindowW(L"BUTTON", L"M +", WS_VISIBLE | WS_CHILD, 140, 360, 50, 30, hwnd, (HMENU)ID_BTN_M_UP, NULL, NULL);
        CreateWindowW(L"BUTTON", L"M -", WS_VISIBLE | WS_CHILD, 195, 360, 50, 30, hwnd, (HMENU)ID_BTN_M_DOWN, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Activar / Parar Alarma", WS_VISIBLE | WS_CHILD, 260, 360, 180, 30, hwnd, (HMENU)ID_BTN_TOGGLE, NULL, NULL);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_BTN_H_UP) alarmHour = (alarmHour + 1) % 24;
        if (id == ID_BTN_H_DOWN) alarmHour = (alarmHour + 23) % 24;
        if (id == ID_BTN_M_UP) alarmMinute = (alarmMinute + 1) % 60;
        if (id == ID_BTN_M_DOWN) alarmMinute = (alarmMinute + 59) % 60;
        if (id == ID_BTN_TOGGLE) {
            if (alarmRinging) {
                alarmRinging = false;
                alarmEnabled = false;
            } else {
                alarmEnabled = !alarmEnabled;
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
            }
        }
        if (st.wMinute != alarmMinute) {
            lastTriggeredMinute = -1;
        }

        if (alarmRinging) {
            Beep(1000, 200); // Pitido de alarma
        }

        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT clientRect;
        GetClientRect(hwnd, &clientRect);

        // Doble buffer para evitar parpadeos
        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBitmap = CreateCompatibleBitmap(hdc, clientRect.right, clientRect.bottom);
        HBITMAP oldBitmap = (HBITMAP)SelectObject(memDC, memBitmap);

        // Fondo oscuro general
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

        // Layout solicitado:
        // Izquierda: Hora (alto completo)
        RECT rectHora = { 20, 20, 310, 340 };
        // Derecha arriba: Minutos (60% superior)
        RECT rectMin = { 325, 20, 560, 210 };
        // Derecha abajo: Segundos (40% inferior)
        RECT rectSeg = { 325, 225, 560, 340 };

        DrawBox(memDC, rectHora, panelColor, borderColor);
        DrawBox(memDC, rectMin, panelColor, borderColor);
        DrawBox(memDC, rectSeg, panelColor, borderColor);

        DrawCenteredText(memDC, rectHora, bufH, 180, RGB(240, 240, 245));
        DrawCenteredText(memDC, rectMin, bufM, 110, RGB(100, 200, 255));
        DrawCenteredText(memDC, rectSeg, bufS, 65, RGB(160, 170, 185));

        // Texto de estado de alarma abajo a la derecha
        RECT rectStatus = { 450, 360, 560, 390 };
        wchar_t alarmText[32];
        swprintf(alarmText, 32, L"%02d:%02d [%s]", alarmHour, alarmMinute, alarmEnabled ? L"ON" : L"OFF");
        DrawCenteredText(memDC, rectStatus, alarmText, 18, alarmEnabled ? RGB(80, 220, 120) : RGB(150, 150, 150));

        BitBlt(hdc, 0, 0, clientRect.right, clientRect.bottom, memDC, 0, 0, SRCCOPY);

        SelectObject(memDC, oldBitmap);
        DeleteObject(memBitmap);
        DeleteDC(memDC);

        EndPaint(hwnd, &ps);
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

    // Tamaño fijo de ventana adaptado al diseño
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr = { 0, 0, 580, 410 };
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
