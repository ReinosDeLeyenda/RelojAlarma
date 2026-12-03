#include "audio_ui.h"
#include "sound_editor.h"
#include <mmsystem.h>
#include <sapi.h>
#include <vector>
#include <cmath>
#include <algorithm>
#include <thread>
#include <atomic>
#include <mutex>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "sapi.lib")

std::wstring currentFontName = L"Segoe UI";
int soundMode = 0;
std::wstring customAudioPath = L"";

static std::atomic<bool> g_alarmThreadRunning(false);
static std::thread g_alarmThread;
static std::mutex g_alarmAudioMutex;

static void InterruptibleSleep(int totalMs) {
    int elapsed = 0;
    while (elapsed < totalMs && g_alarmThreadRunning.load()) {
        int step = (std::min)(25, totalMs - elapsed);
        Sleep(step);
        elapsed += step;
    }
}

static void PlaySoftToneAsync(int freqHz, int durationMs, double volume = 0.55) {
    if (freqHz <= 0 || durationMs <= 0 || !g_alarmThreadRunning.load()) return;
    const int sampleRate = 44100;
    int samples = (sampleRate * durationMs) / 1000;
    std::vector<short> pcm(samples, 0);

    for (int i = 0; i < samples; ++i) {
        double env = 1.0;
        if (i < 400) env = i / 400.0;
        else if (i > samples - 400) env = (samples - i) / 400.0;
        pcm[i] = (short)(32767.0 * volume * env * sin(2.0 * 3.14159265358979 * freqHz * i / sampleRate));
    }

    WAVEFORMATEX wf = {};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = sampleRate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2;
    wf.nAvgBytesPerSec = sampleRate * 2;

    HWAVEOUT hWo = NULL;
    if (waveOutOpen(&hWo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        WAVEHDR wh = {};
        wh.lpData = (LPSTR)pcm.data();
        wh.dwBufferLength = (DWORD)(samples * 2);
        waveOutPrepareHeader(hWo, &wh, sizeof(wh));
        waveOutWrite(hWo, &wh, sizeof(wh));

        InterruptibleSleep(durationMs + 15);
        if (!g_alarmThreadRunning.load()) waveOutReset(hWo);

        waveOutUnprepareHeader(hWo, &wh, sizeof(wh));
        waveOutClose(hWo);
    }
}

static void PlayToneSweepAsync(double fMin, double fMax, int durationMs, double volume = 0.90) {
    if (fMin <= 0 || fMax <= 0 || durationMs <= 0 || !g_alarmThreadRunning.load()) return;
    const int sampleRate = 44100;
    int samples = (sampleRate * durationMs) / 1000;
    std::vector<short> pcm(samples, 0);
    double phase = 0.0;

    for (int i = 0; i < samples; ++i) {
        double t = (double)i / (double)samples;
        double f = fMin * pow(fMax / fMin, t);
        phase += 2.0 * 3.14159265358979 * f / sampleRate;
        double env = (i < 300) ? (i / 300.0) : ((i > samples - 300) ? ((samples - i) / 300.0) : 1.0);
        pcm[i] = (short)(32767.0 * volume * env * sin(phase));
    }

    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, sampleRate, sampleRate * 2, 2, 16, 0 };
    HWAVEOUT hWo = NULL;
    if (waveOutOpen(&hWo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        WAVEHDR wh = { (LPSTR)pcm.data(), (DWORD)(samples * 2), 0, 0, 0, 0, NULL, 0 };
        waveOutPrepareHeader(hWo, &wh, sizeof(wh));
        waveOutWrite(hWo, &wh, sizeof(wh));

        InterruptibleSleep(durationMs + 15);
        if (!g_alarmThreadRunning.load()) waveOutReset(hWo);

        waveOutUnprepareHeader(hWo, &wh, sizeof(wh));
        waveOutClose(hWo);
    }
}

static void PlaySeniorAlertPulseAsync() {
    PlayToneSweepAsync((double)g_customSound.freqStart, (double)g_customSound.freqEnd, g_customSound.pulseMs, 0.95);
    InterruptibleSleep(60);
    PlayToneSweepAsync((double)g_customSound.freqEnd, (double)g_customSound.freqStart, g_customSound.pulseMs, 0.95);
}

static void SpeakTextNativeSapi(ISpVoice* pVoice, const std::wstring& text) {
    if (!pVoice || text.empty() || !g_alarmThreadRunning.load()) return;

    std::wstring xmlText = L"<xml><lang langid='C0A'><rate absspeed='"+std::to_wstring(g_customSound.voiceRate)+L"'>" + text + L"</rate></lang></xml>";
    pVoice->Speak(xmlText.c_str(), SPF_ASYNC | SPF_IS_XML | SPF_PURGEBEFORESPEAK, NULL);

    while (g_alarmThreadRunning.load()) {
        SPVOICESTATUS status = {};
        if (SUCCEEDED(pVoice->GetStatus(&status, NULL))) {
            if (status.dwRunningState == SPRS_DONE) break;
        } else {
            break;
        }
        Sleep(50);
    }

    if (!g_alarmThreadRunning.load()) {
        pVoice->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, NULL);
    }
}

void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color, bool multiline) {
    if (fontSize < 8) fontSize = 8;
    HFONT hFont = CreateFontW(fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, currentFontName.c_str());
    HFONT hOldFont = (HFONT)SelectObject(hdc, hFont);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    if (multiline) {
        RECT calcRect = rect;
        int textH = DrawTextW(hdc, text.c_str(), -1, &calcRect, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
        int boxH = rect.bottom - rect.top;
        if (textH < boxH) rect.top += (boxH - textH) / 2;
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

void StopAlarmSoundAsync() {
    std::lock_guard<std::mutex> lock(g_alarmAudioMutex);
    g_alarmThreadRunning.store(false);
    if (g_alarmThread.joinable()) {
        g_alarmThread.join();
    }
    StopCustomAudio();
}

void StartAlarmSoundAsync(int mode, const std::wstring& path, const std::wstring& voiceText) {
    StopAlarmSoundAsync();

    std::lock_guard<std::mutex> lock(g_alarmAudioMutex);
    soundMode = mode;
    customAudioPath = path;

    if (mode == 2 && !path.empty()) {
        StartCustomAudioFile(path);
        return;
    }

    g_alarmThreadRunning.store(true);
    g_alarmThread = std::thread([mode, voiceText]() {
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        ISpVoice* pVoice = NULL;
        if (mode == 3) {
            if (SUCCEEDED(CoCreateInstance(CLSID_SpVoice, NULL, CLSCTX_ALL, IID_ISpVoice, (void**)&pVoice))) {
                pVoice->SetVolume(100);
            }
        }

        int tick = 0;
        while (g_alarmThreadRunning.load()) {
            if (mode == 0) {
                int cycle = (tick / 24) % 4, step = tick % 24;
                std::vector<int> baseFreqs = { 420, 580, 740, 500 };
                int freq = (std::min)(2100, baseFreqs[cycle] + step * 55);
                int dur = (std::max)(65, 190 - step * 4);
                PlaySoftToneAsync(freq, dur, 0.50);
                if (cycle == 1 || step > 12) {
                    InterruptibleSleep(25);
                    PlaySoftToneAsync(freq + 200, dur, 0.50);
                }
                InterruptibleSleep(250);
            } else if (mode == 1 || mode == 2) {
                PlaySoftToneAsync(1000, 180, 0.55);
                InterruptibleSleep(320);
            } else if (mode == 3) {
                for (int p = 0; p < 3 && g_alarmThreadRunning.load(); ++p) {
                    PlaySeniorAlertPulseAsync();
                    InterruptibleSleep(g_customSound.pauseMs);
                }
                if (g_alarmThreadRunning.load()) {
                    std::wstring msg = voiceText.empty() ? L"Atenci\u00F3n, alarma activada" : (L"Atenci\u00F3n. " + voiceText);
                    SpeakTextNativeSapi(pVoice, msg);
                    InterruptibleSleep(600);
                }
            }
            tick++;
        }

        if (pVoice) {
            pVoice->Release();
        }
        CoUninitialize();
    });
}