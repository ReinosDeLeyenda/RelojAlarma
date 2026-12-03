#pragma once
#include <windows.h>
#include <string>

extern bool optStartMinimized;
extern bool optDebugLogs;
extern bool g_tvWasOffBeforeAlarm;
extern bool g_tvIsNonAndroid;
extern int optAlarmDurationMins;
extern bool optTurnOffTvAfterAlarm;
extern int optHttpPort;
extern bool optMuteSounds;
extern int optDebugLevel;
extern bool optMinimizeToTray;

void LoadOptionsFromFile();
extern bool         optTelegramEnabled;
extern std::wstring optTelegramBotToken;
extern std::wstring optTelegramChatId;
extern bool         optTelegramSendMaps;
bool IsAutoStartEnabled();
void SetAutoStartEnabled(bool enable);
void RegisterOptionsClass(HINSTANCE hInstance);
void OpenOptionsWindow(HWND parent);
