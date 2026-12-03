#include "config_json.h"
#include "pharmacy_finder.h"
#include "strutil.h"
#include "paths.h"
#include "alarm_manager.h"
#include "map_viewer.h"
#include <fstream>
#include <vector>
#include <algorithm>
#include <cwctype>
#include <cstdio>

std::wstring favPharmacy = L"";
std::wstring favGuardPharmacy = L"";
std::vector<CofEntry> cofList;

static HWND hPharmCfgWnd = NULL;
static HWND hEditFavPharm = NULL;
static HWND hEditGuardPharm = NULL;

#define ID_PHCFG_FAV   1301
#define ID_PHCFG_GUARD 1302
#define ID_PHCFG_SAVE  1303







static std::wstring NormalizeLower(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        wchar_t lc = towlower(c);
        if (lc == L'á' || lc == L'à') lc = L'a';
        else if (lc == L'é' || lc == L'è') lc = L'e';
        else if (lc == L'í' || lc == L'ì') lc = L'i';
        else if (lc == L'ó' || lc == L'ò') lc = L'o';
        else if (lc == L'ú' || lc == L'ù') lc = L'u';
        out += lc;
    }
    return out;
}




void LoadCofList() {
    if (!cofList.empty()) return;
    std::wstring fPath = GetExeDirFile(L"colegios_farmacia.txt");
    std::ifstream f(fPath, std::ios::binary);
    if (f.is_open()) {
        std::string line;
        while (std::getline(f, line)) {
            std::wstring wl = Trim(Utf8ToWide(line));
            if (wl.empty() || wl.front() == L'#') continue;
            size_t p1 = wl.find(L'|'), p2 = (p1 != std::wstring::npos) ? wl.find(L'|', p1 + 1) : std::wstring::npos;
            if (p1 != std::wstring::npos && p2 != std::wstring::npos) {
                cofList.push_back({ Trim(wl.substr(0, p1)), Trim(wl.substr(p1 + 1, p2 - p1 - 1)), Trim(wl.substr(p2 + 1)) });
            }
        }
        f.close();
        DeleteFileW(fPath.c_str());
    }
    if (cofList.empty()) {
        cofList.push_back({ L"01,alava,araba,vitoria,gasteiz,llodio,amurrio", L"COF Álava", L"https://cofalava.org" });
        cofList.push_back({ L"48,bizkaia,vizcaya,bilbao,barakaldo,getxo", L"COF Bizkaia", L"https://cofbizkaia.eus" });
        cofList.push_back({ L"20,gipuzkoa,guipuzcoa,donostia,san sebastian,irun", L"COF Gipuzkoa", L"https://cofgipuzkoa.com" });
        cofList.push_back({ L"31,navarra,nafarroa,pamplona,iruna,tudela", L"COF Navarra", L"https://cofnavarra.com" });
    }
}
static int DetectCofIndexFromAddress(const std::wstring& addr) {
    if (cofList.empty()) LoadCofList();
    if (cofList.empty()) return -1;

    std::wstring normAddr = NormalizeLower(addr);
    std::wstring cpPrefix = L"";
    for (size_t i = 0; i + 4 < normAddr.size(); ++i) {
        if (iswdigit(normAddr.at(i)) && iswdigit(normAddr.at(i + 1)) &&
            iswdigit(normAddr.at(i + 2)) && iswdigit(normAddr.at(i + 3)) && iswdigit(normAddr.at(i + 4))) {
            bool leftOk = (i == 0 || !iswdigit(normAddr.at(i - 1)));
            bool rightOk = (i + 5 == normAddr.size() || !iswdigit(normAddr.at(i + 5)));
            if (leftOk && rightOk) {
                cpPrefix = normAddr.substr(i, 2);
                break;
            }
        }
    }

    for (int idx = 0; idx < (int)cofList.size(); ++idx) {
        const std::wstring& kws = cofList.at(idx).keywords;
        size_t start = 0;
        while (true) {
            size_t comma = kws.find(L',', start);
            std::wstring token = Trim((comma == std::wstring::npos) ? kws.substr(start) : kws.substr(start, comma - start));
            if (!token.empty()) {
                if (token.size() == 2 && iswdigit(token.at(0)) && iswdigit(token.at(1))) {
                    if (!cpPrefix.empty() && cpPrefix == token) return idx;
                } else {
                    if (normAddr.find(token) != std::wstring::npos) return idx;
                }
            }
            if (comma == std::wstring::npos) break;
            start = comma + 1;
        }
    }
    return -1;
}

void OpenAutoCofGuardPage() {
    std::wstring homeClean = Trim(homeAddress);
    if (homeClean.empty()) {
        MessageBoxW(NULL, L"Fija primero tu direcci\u00F3n de Casa (con ciudad o c\u00F3digo postal) en 'Alarmas...' para detectar autom\u00E1ticamente tu Colegio Oficial.", L"Falta direcci\u00F3n de Casa", MB_OK | MB_ICONINFORMATION);
        return;
    }

    int idx = DetectCofIndexFromAddress(homeClean);
    if (idx >= 0 && idx < (int)cofList.size()) {
        ShowMapWebView(hMainWnd, cofList.at(idx).url, -1, true);
    } else {
        std::wstring url = L"https://google.com" + UrlEncode(L"farmacias de guardia hoy " + homeClean);
        ShowMapWebView(hMainWnd, url, -1, true);
    }
}

void LoadFavoritePharmacies() {
    if (LoadAllFromJsonFile()) return;
    std::ifstream f(GetExeDirFile(L"farmacias_fav.txt"), std::ios::binary);
    if (!f.is_open()) return;
    std::string line;
    if (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        favPharmacy = Trim(Utf8ToWide(line));
    }
    if (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        favGuardPharmacy = Trim(Utf8ToWide(line));
    }
}

void SaveFavoritePharmacies() {
    SaveAllToJsonFile();
}

void OpenPharmacyFinder(bool onlyOpen, bool byTransit) {
    LoadFavoritePharmacies();
    std::wstring homeClean = Trim(homeAddress);
    std::wstring url = L"https://";
    url += L"www.";
    url += L"google.";
    url += L"com/maps/";

    if (!homeClean.empty()) {
        const wchar_t* modeCode = byTransit ? L"data=!4m2!4m1!3e3" : L"data=!4m2!4m1!3e2";
        std::wstring destQuery = onlyOpen
            ? (L"farmacia abierta ahora cerca de " + homeClean)
            : (L"farmacia cerca de " + homeClean);
        url += L"dir/" + UrlEncode(homeClean) + L"/" + UrlEncode(destQuery) + L"/" + modeCode;
    } else {
        std::wstring q = onlyOpen ? L"farmacias abiertas ahora cercanas" : L"farmacias cercanas";
        url += L"search/" + UrlEncode(q);
    }

    ShowMapWebView(hMainWnd, url, -1, true);
}

void OpenFavoritePharmacyRoute(bool isGuard, bool byTransit) {
    LoadFavoritePharmacies();
    std::wstring target = isGuard ? Trim(favGuardPharmacy) : Trim(favPharmacy);
    if (target.empty()) {
        OpenPharmacyConfigWindow(NULL);
        return;
    }

    std::wstring homeClean = Trim(homeAddress);
    std::wstring url = L"https://";
    url += L"www.";
    url += L"google.";
    url += L"com/maps/dir/";
    const wchar_t* modeCode = byTransit ? L"data=!4m2!4m1!3e3" : L"data=!4m2!4m1!3e2";
    url += (homeClean.empty() ? L"" : UrlEncode(homeClean)) + L"/" + UrlEncode(target) + L"/" + modeCode;

    ShowMapWebView(hMainWnd, url, -1, true);
}
static LRESULT CALLBACK PharmCfgProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        LoadFavoritePharmacies();
        HFONT hFont = CreateFontW(17, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        HWND l1 = CreateWindowW(L"STATIC", L"Mi farmacia favorita (nombre o direcci\u00F3n):",
            WS_VISIBLE | WS_CHILD, 18, 15, 420, 20, hwnd, NULL, NULL, NULL);
        SendMessageW(l1, WM_SETFONT, (WPARAM)hFont, TRUE);

        hEditFavPharm = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", favPharmacy.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL, 18, 38, 425, 26, hwnd, (HMENU)ID_PHCFG_FAV, NULL, NULL);
        SendMessageW(hEditFavPharm, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND l2 = CreateWindowW(L"STATIC", L"Mi farmacia de guardia favorita (servicio ventanilla / 24h):",
            WS_VISIBLE | WS_CHILD, 18, 76, 420, 20, hwnd, NULL, NULL, NULL);
        SendMessageW(l2, WM_SETFONT, (WPARAM)hFont, TRUE);

        hEditGuardPharm = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", favGuardPharmacy.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL, 18, 99, 425, 26, hwnd, (HMENU)ID_PHCFG_GUARD, NULL, NULL);
        SendMessageW(hEditGuardPharm, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND bSave = CreateWindowW(L"BUTTON", L"Guardar Favoritas",
            WS_VISIBLE | WS_CHILD, 40, 142, 175, 32, hwnd, (HMENU)ID_PHCFG_SAVE, NULL, NULL);
        SendMessageW(bSave, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND bCofFile = CreateWindowW(L"BUTTON", L"Editar Webs Colegios...",
            WS_VISIBLE | WS_CHILD, 230, 142, 195, 32, hwnd, (HMENU)1304, NULL, NULL);
        SendMessageW(bCofFile, WM_SETFONT, (WPARAM)hFont, TRUE);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_PHCFG_SAVE) {
            wchar_t b1[256] = {}, b2[256] = {};
            GetWindowTextW(hEditFavPharm, b1, 256);
            GetWindowTextW(hEditGuardPharm, b2, 256);
            favPharmacy = Trim(b1);
            favGuardPharmacy = Trim(b2);
            SaveFavoritePharmacies();
            MessageBoxW(hwnd, L"Farmacias favoritas guardadas.", L"Farmacias", MB_OK | MB_ICONINFORMATION);
            DestroyWindow(hwnd);
            hPharmCfgWnd = NULL;
        } else if (id == 1304) {
            LoadCofList();
            SaveAllToJsonFile(); ShellExecuteW(NULL, L"open", GetDefaultJsonPath().c_str(), NULL, NULL, SW_SHOWNORMAL);
        }
        break;
    }

    case WM_DESTROY:
        hPharmCfgWnd = NULL;
        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        hPharmCfgWnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void RegisterPharmacyConfigClass(HINSTANCE hInstance) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = PharmCfgProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"PharmacyConfigWndClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);
}

void OpenPharmacyConfigWindow(HWND parent) {
    if (hPharmCfgWnd && !IsWindow(hPharmCfgWnd)) hPharmCfgWnd = NULL;
    if (!hPharmCfgWnd) {
        hPharmCfgWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PharmacyConfigWndClass", L"Configurar Farmacias y Colegios",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 475, 225, NULL, NULL, GetModuleHandle(NULL), NULL);
        if (hPharmCfgWnd && IsWindow(hPharmCfgWnd)) {
            SetWindowPos(hPharmCfgWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        ShowWindow(hPharmCfgWnd, SW_SHOW);
        UpdateWindow(hPharmCfgWnd);
    } else {
        SetWindowPos(hPharmCfgWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        ShowWindow(hPharmCfgWnd, SW_RESTORE);
        SetForegroundWindow(hPharmCfgWnd);
    }
}
