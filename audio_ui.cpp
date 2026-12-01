#include "audio_ui.h"
#include <mmsystem.h>
#include <algorithm>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winmm.lib")

std::wstring currentFontName = L"Segoe UI";
int soundMode = 0;
std::wstring customAudioPath = L"";

void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color, bool multiline) {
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

void StartCustomAudioFile(const std::wstring& path) {
    customAudioPath = path;
    if (customAudioPath.empty()) return;
    StopCustomAudio();
    std::wstring openCmd = L"open \"" + customAudioPath + L"\" alias alarm_audio";
    if (mciSendStringW(openCmd.c_str(), NULL, 0, NULL) == 0) {
        mciSendStringW(L"play alarm_audio repeat", NULL, 0, NULL);
    }
}

void PlayAlarmStepMode(int tick, int mode, const std::wstring& path) {
    soundMode = mode;
    customAudioPath = path;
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
