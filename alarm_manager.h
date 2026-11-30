#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct AlarmItem {
    int hour;
    int minute;
    std::wstring message;
    bool enabled;
    int type; // 0: Normal, 1: Cita cerca, 2: Cita lejos
};

extern std::vector<AlarmItem> alarms;
extern HWND hMainWnd;
extern HWND hMgrWnd;

void LoadAlarmsFromFile();
void SaveAlarmsToFile();
void RegisterAlarmManagerClass(HINSTANCE hInstance);
void OpenAlarmManagerWindow(HWND parent);
