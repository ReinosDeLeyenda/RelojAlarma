#pragma once
#include <windows.h>
#include <string>

extern bool optTvEnabled;
extern std::wstring optTvMac;
extern std::wstring optTvIp;

void SendWakeOnLan(const std::wstring& macStr);
void TriggerTvAlarmCast(int alarmIndex, const std::wstring& alertText);