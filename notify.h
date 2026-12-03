#pragma once
#include <windows.h>
#include <string>

// Notifica una alarma por todos los canales externos (Telegram, etc.)
// alarmIdx: indice en el vector global 'alarms'. -1 si no aplica.
// txt: texto de la alarma (ya formateado).
void NotifyAlarm(int alarmIdx, const std::wstring& txt);