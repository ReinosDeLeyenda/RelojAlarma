#pragma once
#include <windows.h>
#include <string>
#include <vector>
extern bool optTvEnabled;
extern std::wstring optTvName, optTvPin;
extern std::vector<std::wstring> optTvMacs;
void SendWakeOnLan(const std::wstring& macStr);
void SendWakeOnLanAll();
void TriggerTvAlarmCast(int alarmIndex, const std::wstring& alertText);
void StopTvAlarmCast();
