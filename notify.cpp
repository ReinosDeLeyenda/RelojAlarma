#include "notify.h"
#include "telegram_notify.h"
#include "alarm_manager.h"
#include <vector>
#include <thread>
#include <string>

void NotifyAlarm(int alarmIdx, const std::wstring& txt) {
    if (alarmIdx >= 0 && alarmIdx < (int)alarms.size()) {
        const auto& al = alarms.at(alarmIdx);
        if (!al.medGroups.empty()) {
            // Alarma de medicinas: 1 mensaje + N fotos
            std::vector<std::pair<std::wstring, std::vector<std::wstring>>> groups;
            for (const auto& g : al.medGroups) {
                groups.push_back({ g.name, g.photos });
            }
            std::wstring mainTxt = al.message;
            std::thread([mainTxt, groups]() {
                TelegramNotifyAlarmWithMeds(mainTxt, groups);
            }).detach();
        } else {
            // Alarma normal o cita: mensaje de texto (con mapa si es cita)
            std::thread([txt]() {
                TelegramNotifyAlarm(txt, L"Alarma disparada en el reloj");
            }).detach();
        }
    } else {
        // Sin indice (ej. prueba): mensaje de texto
        std::thread([txt]() {
            TelegramNotifyAlarm(txt, L"Alarma disparada en el reloj");
        }).detach();
    }
}