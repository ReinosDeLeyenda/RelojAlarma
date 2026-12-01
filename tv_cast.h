#pragma once
#include <windows.h>
#include <string>
#include <vector>
struct SmartTvDevice { std::wstring name, ip, mac, tvType; };
extern bool optTvEnabled;
extern bool optTvCastMaps;
extern bool optServerMode;
extern std::wstring optTvName, optTvPin;
extern int optTvMethod;
extern std::vector<std::wstring> optTvMacs;
void SendWakeOnLan(const std::wstring& macStr);
void SendWakeOnLanAll();
void TriggerTvAlarmCast(int alarmIndex, const std::wstring& alertText);
void StopTvAlarmCast();
std::vector<SmartTvDevice> DiscoverSmartTvs(int timeoutMs = 2200);

void CastBitmapFileToTv(const std::wstring& bmpOrJpgPath, const std::wstring& titleText);


