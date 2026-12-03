#pragma once
#include <windows.h>
#include <string>

extern std::wstring currentFontName;
extern int soundMode;
extern std::wstring customAudioPath;

void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color, bool multiline = false);
void DrawBox(HDC hdc, RECT rect, COLORREF bgColor, COLORREF borderColor);
void StopCustomAudio();
void StartCustomAudioFile(const std::wstring& path);

void StartAlarmSoundAsync(int mode, const std::wstring& path, const std::wstring& voiceText = L"");
void StopAlarmSoundAsync();