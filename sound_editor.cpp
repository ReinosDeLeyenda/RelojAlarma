#include "sound_editor.h"
#include "audio_ui.h"
#include "window_util.h"
#include "strutil.h"
#include <commctrl.h>
#include <commdlg.h>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdio>

#pragma comment(lib, "comctl32.lib")

CustomSoundParams g_customSound;

static HWND hSndEdWnd = NULL;
static HWND hParentCombo = NULL;
static std::wstring* pTargetSoundPath = nullptr;
static int edSoundMode = 3;
static bool edIsPlaying = false;

static HWND hSldF1 = NULL, hSldF2 = NULL, hSldDur = NULL, hSldPause = NULL, hSldRate = NULL;
static HWND hLblF1 = NULL, hLblF2 = NULL, hLblDur = NULL, hLblPause = NULL, hLblRate = NULL;
static HWND hBtnEdPlay = NULL, hBtnEdFile = NULL;

#define ID_SE_F1      1501
#define ID_SE_F2      1502
#define ID_SE_DUR     1503
#define ID_SE_PAUSE   1504
#define ID_SE_RATE    1505
#define ID_SE_PLAY    1506
#define ID_SE_FILE    1507
#define ID_SE_RESET   1508
#define ID_SE_CLOSE   1509

static void UpdateSliderLabels() {
    wchar_t b[64];
    swprintf(b, 64, L"Frecuencia inicial: %d Hz", g_customSound.freqStart);
    if (hLblF1) SetWindowTextW(hLblF1, b);
    swprintf(b, 64, L"Frecuencia pico: %d Hz", g_customSound.freqEnd);
    if (hLblF2) SetWindowTextW(hLblF2, b);
    swprintf(b, 64, L"Duraci\u00F3n pulso: %d ms", g_customSound.pulseMs);
    if (hLblDur) SetWindowTextW(hLblDur, b);
    swprintf(b, 64, L"Pausa entre pulsos: %d ms", g_customSound.pauseMs);
    if (hLblPause) SetWindowTextW(hLblPause, b);
    swprintf(b, 64, L"Velocidad voz: %d", g_customSound.voiceRate);
    if (hLblRate) SetWindowTextW(hLblRate, b);
}

static void SyncSlidersFromParams() {
    if (hSldF1) SendMessageW(hSldF1, TBM_SETPOS, TRUE, g_customSound.freqStart);
    if (hSldF2) SendMessageW(hSldF2, TBM_SETPOS, TRUE, g_customSound.freqEnd);
    if (hSldDur) SendMessageW(hSldDur, TBM_SETPOS, TRUE, g_customSound.pulseMs);
    if (hSldPause) SendMessageW(hSldPause, TBM_SETPOS, TRUE, g_customSound.pauseMs);
    if (hSldRate) SendMessageW(hSldRate, TBM_SETPOS, TRUE, g_customSound.voiceRate);
    UpdateSliderLabels();
}

static void DrawWaveformPreview(HDC hdc, RECT rc) {
    HBRUSH bg = CreateSolidBrush(RGB(18, 22, 30));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(70, 120, 175));
    HPEN oldPen = (HPEN)SelectObject(hdc, borderPen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);

    int midY = (rc.top + rc.bottom) / 2;
    HPEN gridPen = CreatePen(PS_DOT, 1, RGB(50, 65, 85));
    SelectObject(hdc, gridPen);
    MoveToEx(hdc, rc.left + 2, midY, NULL);
    LineTo(hdc, rc.right - 2, midY);

    int W = rc.right - rc.left - 8;
    int H = (rc.bottom - rc.top - 12) / 2;
    if (W > 10 && H > 5) {
        HPEN wavePen = CreatePen(PS_SOLID, 2, RGB(80, 235, 145));
        SelectObject(hdc, wavePen);
        double totalMs = (double)(g_customSound.pulseMs * 2 + g_customSound.pauseMs);
        double phase = 0.0;
        for (int x = 0; x < W; ++x) {
            double tMs = ((double)x / (double)W) * totalMs;
            double amp = 0.0;
            double freq = (double)g_customSound.freqStart;
            if (tMs <= g_customSound.pulseMs) {
                double u = tMs / (double)g_customSound.pulseMs;
                freq = g_customSound.freqStart * pow((double)g_customSound.freqEnd / (std::max)(1, g_customSound.freqStart), u);
                amp = sin(u * 3.14159265);
            } else if (tMs > g_customSound.pulseMs + g_customSound.pauseMs) {
                double u = (tMs - g_customSound.pulseMs - g_customSound.pauseMs) / (double)g_customSound.pulseMs;
                freq = g_customSound.freqEnd * pow((double)g_customSound.freqStart / (std::max)(1, g_customSound.freqEnd), u);
                amp = sin(u * 3.14159265);
            }
            phase += (freq * 0.045) * 0.15;
            int y = midY - (int)(amp * H * 0.88 * sin(phase));
            if (x == 0) MoveToEx(hdc, rc.left + 4 + x, y, NULL);
            else LineTo(hdc, rc.left + 4 + x, y);
        }
        SelectObject(hdc, oldPen);
        DeleteObject(wavePen);
    }
    SelectObject(hdc, oldPen);
    DeleteObject(borderPen);
    DeleteObject(gridPen);
}
static LRESULT CALLBACK SoundEditorProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        INITCOMMONCONTROLSEX icex = { sizeof(icex), ICC_BAR_CLASSES };
        InitCommonControlsEx(&icex);
        HFONT hf = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        auto mkLbl = [&](const wchar_t* txt, int y) {
            HWND h = CreateWindowW(L"STATIC", txt, WS_VISIBLE | WS_CHILD, 18, y, 220, 20, hwnd, NULL, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)hf, TRUE);
            return h;
        };
        auto mkSld = [&](int id, int y, int minV, int maxV) {
            HWND h = CreateWindowW(TRACKBAR_CLASSW, L"", WS_VISIBLE | WS_CHILD | TBS_HORZ | TBS_NOTICKS,
                245, y - 2, 270, 26, hwnd, (HMENU)(UINT_PTR)id, NULL, NULL);
            SendMessageW(h, TBM_SETRANGE, TRUE, MAKELONG(minV, maxV));
            return h;
        };
        hLblF1    = mkLbl(L"Frecuencia inicial:", 150);
        hSldF1    = mkSld(ID_SE_F1, 150, 200, 1500);
        hLblF2    = mkLbl(L"Frecuencia pico:", 184);
        hSldF2    = mkSld(ID_SE_F2, 184, 300, 2500);
        hLblDur   = mkLbl(L"Duraci\u00F3n pulso:", 218);
        hSldDur   = mkSld(ID_SE_DUR, 218, 80, 800);
        hLblPause = mkLbl(L"Pausa entre pulsos:", 252);
        hSldPause = mkSld(ID_SE_PAUSE, 252, 40, 800);
        hLblRate  = mkLbl(L"Velocidad voz:", 286);
        hSldRate  = mkSld(ID_SE_RATE, 286, -5, 3);
        SyncSlidersFromParams();

        hBtnEdPlay = CreateWindowW(L"BUTTON", L"Probar Sonido", WS_VISIBLE | WS_CHILD, 18, 330, 135, 30, hwnd, (HMENU)ID_SE_PLAY, NULL, NULL);
        SendMessageW(hBtnEdPlay, WM_SETFONT, (WPARAM)hf, TRUE);
        hBtnEdFile = CreateWindowW(L"BUTTON", L"Elegir MP3/WAV...", WS_VISIBLE | WS_CHILD, 162, 330, 135, 30, hwnd, (HMENU)ID_SE_FILE, NULL, NULL);
        SendMessageW(hBtnEdFile, WM_SETFONT, (WPARAM)hf, TRUE);
        HWND bReset = CreateWindowW(L"BUTTON", L"Restaurar", WS_VISIBLE | WS_CHILD, 306, 330, 100, 30, hwnd, (HMENU)ID_SE_RESET, NULL, NULL);
        SendMessageW(bReset, WM_SETFONT, (WPARAM)hf, TRUE);
        HWND bClose = CreateWindowW(L"BUTTON", L"Listo", WS_VISIBLE | WS_CHILD, 415, 330, 100, 30, hwnd, (HMENU)ID_SE_CLOSE, NULL, NULL);
        SendMessageW(bClose, WM_SETFONT, (WPARAM)hf, TRUE);
        break;
    }
    case WM_HSCROLL: {
        if (hSldF1)    g_customSound.freqStart = (int)SendMessageW(hSldF1, TBM_GETPOS, 0, 0);
        if (hSldF2)    g_customSound.freqEnd   = (int)SendMessageW(hSldF2, TBM_GETPOS, 0, 0);
        if (hSldDur)   g_customSound.pulseMs   = (int)SendMessageW(hSldDur, TBM_GETPOS, 0, 0);
        if (hSldPause) g_customSound.pauseMs   = (int)SendMessageW(hSldPause, TBM_GETPOS, 0, 0);
        if (hSldRate)  g_customSound.voiceRate = (int)SendMessageW(hSldRate, TBM_GETPOS, 0, 0);
        UpdateSliderLabels();
        RECT waveRc = { 18, 14, 515, 134 };
        InvalidateRect(hwnd, &waveRc, FALSE);
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_SE_PLAY) {
            if (edIsPlaying) {
                StopAlarmSoundAsync(); edIsPlaying = false;
                if (hBtnEdPlay) SetWindowTextW(hBtnEdPlay, L"Probar Sonido");
            } else {
                int modeNow = hParentCombo ? (int)SendMessageW(hParentCombo, CB_GETCURSEL, 0, 0) : edSoundMode;
                std::wstring p = pTargetSoundPath ? *pTargetSoundPath : L"";
                StartAlarmSoundAsync(modeNow, p, L"Prueba de sonido personalizado");
                edIsPlaying = true;
                if (hBtnEdPlay) SetWindowTextW(hBtnEdPlay, L"Detener");
            }
        } else if (id == ID_SE_FILE) {
            OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
            wchar_t fName[MAX_PATH] = L"";
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Audio (MP3, WAV)\0*.mp3;*.wav\0Todos\0*.*\0";
            ofn.lpstrFile = fName; ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                if (pTargetSoundPath) *pTargetSoundPath = fName;
                if (hParentCombo) SendMessageW(hParentCombo, CB_SETCURSEL, 2, 0);
            }
        } else if (id == ID_SE_RESET) {
            g_customSound = CustomSoundParams{};
            SyncSlidersFromParams();
            RECT waveRc = { 18, 14, 515, 134 };
            InvalidateRect(hwnd, &waveRc, FALSE);
        } else if (id == ID_SE_CLOSE) {
            if (edIsPlaying) { StopAlarmSoundAsync(); edIsPlaying = false; }
            DestroyWindow(hwnd); hSndEdWnd = NULL;
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, (HBRUSH)(COLOR_WINDOW + 1));
        RECT waveRc = { 18, 14, 515, 134 };
        DrawWaveformPreview(hdc, waveRc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
    case WM_CLOSE:
        if (edIsPlaying) { StopAlarmSoundAsync(); edIsPlaying = false; }
        if (uMsg == WM_CLOSE) DestroyWindow(hwnd);
        hSndEdWnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void RegisterSoundEditorClass(HINSTANCE hInstance) {
    WNDCLASSW wc = {}; wc.lpfnWndProc = SoundEditorProc; wc.hInstance = hInstance;
    wc.lpszClassName = L"SoundEditorWndClass"; wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);
}

void OpenSoundEditorWindow(HWND parent, int initialMode, std::wstring* pSoundPath, HWND comboModeHwnd) {
    (void)parent; edSoundMode = initialMode; pTargetSoundPath = pSoundPath; hParentCombo = comboModeHwnd;
    RegisterSoundEditorClass(GetModuleHandleW(NULL));
    ShowSingletonTopmostWindow(hSndEdWnd, L"SoundEditorWndClass", L"Editor de Onda y Sonido de Alarma",
                               CW_USEDEFAULT, CW_USEDEFAULT, 545, 415);
}