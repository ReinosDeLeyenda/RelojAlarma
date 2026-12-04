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

// Envia 1 mensaje de texto + 1 mensaje por cada foto de cada grupo de medicinas.
// groups: vector de {nombre, vector<rutas de fotos>}
bool TelegramNotifyAlarmWithMeds(const std::wstring& alarmText,
                                 const std::vector<std::pair<std::wstring, std::vector<std::wstring>>>& groups);
// Envia una foto con pie de foto (multipart/form-data)
bool TelegramSendPhoto(const std::wstring& photoPath, const std::wstring& caption);
bool TelegramSendMediaGroup(const std::vector<std::wstring>& photoPaths, const std::wstring& caption);