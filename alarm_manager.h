#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct AlarmItem {
    int hour;
    int minute;
    std::wstring message;
    bool enabled;
};

extern std::vector<AlarmItem> alarms;
extern HWND hMainWnd;
extern HWND hMgrWnd;

void LoadAlarmsFromFile();
void SaveAlarmsToFile();
void RegisterAlarmManagerClass(HINSTANCE hInstance);
void OpenAlarmManagerWindow(HWND parent);
