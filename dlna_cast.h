#pragma once
#include <string>
void StartDlnaCast(int alarmIdx, const std::wstring& text, const std::wstring& target);
void StopDlnaCast();

void CastCustomImageToTv(const std::wstring& imgPath, const std::wstring& titleText, const std::wstring& target);
int GetAdbWarnState();
void CheckAdbAuthAsync();

void TvStandbyByAdb(const std::wstring& tvIp);
