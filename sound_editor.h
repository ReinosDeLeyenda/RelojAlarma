#pragma once
#include <windows.h>
#include <string>

struct CustomSoundParams {
    int freqStart = 450;
    int freqEnd = 950;
    int pulseMs = 380;
    int pauseMs = 160;
    int voiceRate = -2;
};

extern CustomSoundParams g_customSound;

void RegisterSoundEditorClass(HINSTANCE hInstance);
void OpenSoundEditorWindow(HWND parent, int initialMode, std::wstring* pSoundPath, HWND comboModeHwnd);