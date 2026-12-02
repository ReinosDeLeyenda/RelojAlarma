#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct CofEntry {
    std::wstring keywords;
    std::wstring name;
    std::wstring url;
};

extern std::wstring favPharmacy;
extern std::wstring favGuardPharmacy;
extern std::vector<CofEntry> cofList;

void LoadFavoritePharmacies();
void SaveFavoritePharmacies();
void LoadCofList();
void OpenAutoCofGuardPage();
void OpenPharmacyFinder(bool onlyOpen = false, bool byTransit = false);
void OpenFavoritePharmacyRoute(bool isGuard, bool byTransit = false);
void RegisterPharmacyConfigClass(HINSTANCE hInstance);
void OpenPharmacyConfigWindow(HWND parent);
