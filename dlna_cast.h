#pragma once
#include <string>
void StartDlnaCast(int alarmIdx, const std::wstring& text, const std::wstring& target);
void StopDlnaCast();

void CastCustomImageToTv(const std::wstring& imgPath, const std::wstring& titleText, const std::wstring& target);
int GetAdbWarnState();

void ResetAdbWarnState();
void CheckAdbAuthAsync();

void TvStandbyByAdb(const std::wstring& tvIp);
bool TvIsOnByAdb(const std::wstring& tvIp);
void TvVolumeUpByAdb(const std::wstring& tvIp);
void TvVolumeDownByAdb(const std::wstring& tvIp);
void TvChannelUpByAdb(const std::wstring& tvIp);
void TvChannelDownByAdb(const std::wstring& tvIp);
