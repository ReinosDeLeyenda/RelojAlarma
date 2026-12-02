#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct MedGroup {
    std::wstring name;
    std::vector<std::wstring> photos;
    bool deleted = false;
};

struct AlarmItem {
    int hour;
    int minute;
    std::wstring message;
    std::wstring destination;
    bool enabled;
    int type; // 0: Normal, 1: Cita, 2: Medicinas
    int travelMinutes;
    std::vector<MedGroup> medGroups;
    int soundMode; // 0: Progresivo, 1: Pitido, 2: Archivo MP3/WAV
    std::wstring soundPath;
    int year = 0;
    int month = 0;
    int day = 0;
    bool deleted = false;
};

extern std::vector<AlarmItem> alarms;
extern std::vector<MedGroup> libraryGroups;
extern std::wstring homeAddress;
extern HWND hMainWnd;
extern HWND hMgrWnd;

void LoadConfigAndAlarms();
void SaveAlarmsToFile();
void SaveLibraryGroupsToFile();
void SaveHomeAddressToFile();
void UpdateAlarmTravelTime(int alarmIndex, int minutes);
void TriggerTestAlarm(int alarmIndex);
void OpenGoogleCalendarEvent(const AlarmItem& item);
std::wstring BuildTransitUrlForAlarm(const std::wstring& destination, int arrivalHour, int arrivalMinute, int year, int month, int day);
void OpenGoogleMapsTransitRoute(const std::wstring& destination, int arrivalHour = -1, int arrivalMinute = -1, int alarmIndex = -1, int year = 0, int month = 0, int day = 0);
void RegisterAlarmManagerClass(HINSTANCE hInstance);
void OpenAlarmManagerWindow(HWND parent);
