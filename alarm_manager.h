#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct AlarmItem {
    int hour;
    int minute;
    std::wstring message;
    std::wstring destination;
    bool enabled;
    int type; // 0: Normal, 1: Cita cerca, 2: Cita lejos
};

extern std::vector<AlarmItem> alarms;
extern std::wstring homeAddress;
extern HWND hMainWnd;
extern HWND hMgrWnd;

void LoadConfigAndAlarms();
void SaveAlarmsToFile();
void SaveHomeAddressToFile();
void OpenGoogleMapsTransitRoute(const std::wstring& destination, int arrivalHour = -1, int arrivalMinute = -1);
void RegisterAlarmManagerClass(HINSTANCE hInstance);
void OpenAlarmManagerWindow(HWND parent);