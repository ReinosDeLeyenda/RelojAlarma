#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <utility>

extern std::wstring optTelegramBotToken;
extern std::wstring optTelegramChatId;
extern bool         optTelegramEnabled;
extern bool         optTelegramSendMaps;

bool TelegramSendMessage(const std::wstring& text, bool silent = false);
bool TelegramSendMessageWithButtons(const std::wstring& text,
                                    const std::vector<std::pair<std::wstring,std::wstring>>& buttons);
void TelegramNotifyAlarm(const std::wstring& alarmLabel,
                         const std::wstring& extraText = L"",
                         const std::wstring& mapUrl    = L"");
std::wstring TelegramGetLastError();
bool TelegramTestConnection();