#pragma once
#include <string>

// Escribe una linea en startup.log (junto al .exe) con el formato:
//   "[YYYY-MM-DD HH:MM:SS.mmm] [TAG] mensaje"
// Solo escribe si optDebugLogs esta activo.
void AppLog(const std::wstring& tag, const std::wstring& msg);
void AppLog(const std::wstring& tag, const std::string& msg);
void AppLog(const std::wstring& tag, const char* msg);
void AppLog(const std::wstring& tag, const wchar_t* msg);

// Fuerza la escritura aunque optDebugLogs este desactivado.
// Util para logs criticos (arranque, actualizacion).
void AppLogForce(const std::wstring& tag, const std::wstring& msg);