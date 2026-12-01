#pragma once
#include <windows.h>
#include <string>

extern std::wstring favPharmacy;
extern std::wstring favGuardPharmacy;

void LoadFavoritePharmacies();
void SaveFavoritePharmacies();
void OpenPharmacyFinder(bool onlyOpen = false, bool byTransit = false);
void OpenFavoritePharmacyRoute(bool isGuard, bool byTransit = false);
void RegisterPharmacyConfigClass(HINSTANCE hInstance);
void OpenPharmacyConfigWindow(HWND parent);