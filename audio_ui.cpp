#include "audio_ui.h"
#include <mmsystem.h>
#include <vector>
#include <cmath>
#include <algorithm>
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winmm.lib")
std::wstring currentFontName = L"Segoe UI";
int soundMode = 0;
std::wstring customAudioPath = L"";
static void PlaySoftTone(int freqHz, int durationMs) {
  if (freqHz <= 0 || durationMs <= 0) return;
  const int sampleRate = 44100;
  int samples = (sampleRate * durationMs) / 1000;
  std::vector<short> pcm(samples, 0);
  for (int i = 0; i < samples; ++i) {
    double env = 1.0;
    if (i < 400) env = i / 400.0;
    else if (i > samples - 400) env = (samples - i) / 400.0;
    pcm[i] = (short)(14000.0 * env * sin(2.0 * 3.14159265358979 * freqHz * i / sampleRate));
  }
  WAVEFORMATEX wf = {}; wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 1;
  wf.nSamplesPerSec = sampleRate; wf.wBitsPerSample = 16; wf.nBlockAlign = 2; wf.nAvgBytesPerSec = sampleRate * 2;
  HWAVEOUT hWo = NULL;
  if (waveOutOpen(&hWo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
    WAVEHDR wh = {}; wh.lpData = (LPSTR)pcm.data(); wh.dwBufferLength = (DWORD)(samples * 2);
    waveOutPrepareHeader(hWo, &wh, sizeof(wh));
    waveOutWrite(hWo, &wh, sizeof(wh));
    Sleep(durationMs + 15);
    waveOutUnprepareHeader(hWo, &wh, sizeof(wh));
    waveOutClose(hWo);
  }
}
void DrawCenteredText(HDC hdc, RECT rect, const std::wstring& text, int fontSize, COLORREF color, bool multiline) {
  if (fontSize < 8) fontSize = 8;
  HFONT hFont = CreateFontW(fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, currentFontName.c_str());
  HFONT hOldFont = (HFONT)SelectObject(hdc, hFont);
  SetTextColor(hdc, color); SetBkMode(hdc, TRANSPARENT);
  if (multiline) {
    RECT calcRect = rect;
    int textH = DrawTextW(hdc, text.c_str(), -1, &calcRect, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
    int boxH = rect.bottom - rect.top;
    if (textH < boxH) rect.top += (boxH - textH) / 2;
    DrawTextW(hdc, text.c_str(), -1, &rect, DT_CENTER | DT_WORDBREAK);
  } else {
    DrawTextW(hdc, text.c_str(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }
  SelectObject(hdc, hOldFont); DeleteObject(hFont);
}
void DrawBox(HDC hdc, RECT rect, COLORREF bgColor, COLORREF borderColor) {
  HBRUSH hBrush = CreateSolidBrush(bgColor); HPEN hPen = CreatePen(PS_SOLID, 2, borderColor);
  HBRUSH hOldBrush = (HBRUSH)SelectObject(hdc, hBrush); HPEN hOldPen = (HPEN)SelectObject(hdc, hPen);
  Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);
  SelectObject(hdc, hOldBrush); SelectObject(hdc, hOldPen); DeleteObject(hBrush); DeleteObject(hPen);
}
void StopCustomAudio() {
  mciSendStringW(L"stop alarm_audio", NULL, 0, NULL);
  mciSendStringW(L"close alarm_audio", NULL, 0, NULL);
}
void StartCustomAudioFile(const std::wstring& path) {
  customAudioPath = path; if (customAudioPath.empty()) return;
  StopCustomAudio();
  std::wstring openCmd = L"open \"" + customAudioPath + L"\" alias alarm_audio";
  if (mciSendStringW(openCmd.c_str(), NULL, 0, NULL) == 0) mciSendStringW(L"play alarm_audio repeat", NULL, 0, NULL);
}
static void PlayToneSweep(double fMin, double fMax, int durationMs, double volume = 0.75) {
  if (fMin <= 0 || fMax <= fMin || durationMs <= 0) return;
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
    Sleep(durationMs + 15);
    waveOutUnprepareHeader(hWo, &wh, sizeof(wh));
    waveOutClose(hWo);
  }
}

static void SpeakAlarmText(const std::wstring& text) {
  if (text.empty()) return;
  std::wstring safe = text;
  for (auto& c : safe) { if (c == L'\'') c = L'"'; if (c == L'\r' || c == L'\n') c = L' '; }
  std::wstring psCmd = L"Add-Type -AssemblyName System.Speech; $s = New-Object System.Speech.Synthesis.SpeechSynthesizer; $s.SelectVoiceByHints(0,0,0,[cultureinfo]'es-ES'); $s.Rate = -1; $s.Volume = 100; $s.Speak('" + safe + L"');";
  std::wstring cmdLine = L"powershell.exe -NoProfile -WindowStyle Hidden -Command \"" + psCmd + L"\"";
  STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi = {}; std::vector<wchar_t> cb(cmdLine.begin(), cmdLine.end()); cb.push_back(0);
  if (CreateProcessW(NULL, cb.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

void PlayAlarmStepMode(int tick, int mode, const std::wstring& path, const std::wstring& voiceText) {
  soundMode = mode; customAudioPath = path;
  if (soundMode == 0) {
    int cycle = (tick / 24) % 4, step = tick % 24;
    std::vector<int> baseFreqs = { 420, 580, 740, 500 };
    int freq = (std::min)(2100, baseFreqs[cycle] + step * 55);
    int dur = (std::max)(65, 190 - step * 4);
    PlaySoftTone(freq, dur);
    if (cycle == 1 || step > 12) { Sleep(25); PlaySoftTone(freq + 200, dur); }
  } else if (soundMode == 1 || (soundMode == 2 && customAudioPath.empty())) {
    PlaySoftTone(1000, 180);
  } else if (soundMode == 3) {
    int phaseTick = tick % 20;
    if (phaseTick == 0 || phaseTick == 3) PlayToneSweep(250.0, 3500.0, 450, 0.75);
    else if (phaseTick == 6) SpeakAlarmText(voiceText.empty() ? L"Atenci\u00F3n, alarma activada" : voiceText);
  }
}
