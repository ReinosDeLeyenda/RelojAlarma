#pragma once
#include <windows.h>
#include <string>

// Devuelve la carpeta del ejecutable, con barra final: "C:\...\RelojAlarma\"
std::wstring GetExeDir();

// Devuelve la ruta completa del ejecutable: "C:\...\RelojAlarma.exe"
std::wstring GetExeFile();

// Devuelve la ruta completa de un archivo junto al ejecutable:
// GetExeDirFile(L"config.json") -> "C:\...\RelojAlarma\config.json"
std::wstring GetExeDirFile(const std::wstring& fileName);

// Devuelve la carpeta "imagenes" junto al ejecutable (la crea si no existe).
std::wstring GetImagesFolder();

// Si la ruta es relativa (no tiene ':' ni empieza por '\\'), le antepone GetExeDir().
// Si ya es absoluta, la devuelve tal cual.
std::wstring ResolveRelativePath(const std::wstring& path);