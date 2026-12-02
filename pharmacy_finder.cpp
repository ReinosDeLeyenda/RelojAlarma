#include "config_json.h"
#include "pharmacy_finder.h"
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

static std::string WideToUtf8Pharm(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::vector<char> buf(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, buf.data(), size, NULL, NULL);
    return std::string(buf.data());
}

static std::wstring Utf8ToWidePharm(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    std::vector<wchar_t> buf(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, buf.data(), size);
    return std::wstring(buf.data());
}

static std::wstring TrimPharm(const std::wstring& s) {
    size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return L"";
    size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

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

static std::wstring UrlEncodePharm(const std::wstring& wstr) {
    std::string utf8 = WideToUtf8Pharm(wstr);
    std::wstring encoded;
    wchar_t hexBuf[8] = {};
    for (unsigned char c : utf8) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += (wchar_t)c;
        } else if (c == ' ') {
            encoded += L'+';
        } else {
            swprintf(hexBuf, 8, L"%%%02X", c);
            encoded += hexBuf;
        }
    }
    return encoded;
}

static std::wstring GetExeFilePharm(const std::wstring& fname) {
    wchar_t exePath[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring p(exePath);
    size_t pos = p.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? (p.substr(0, pos + 1) + fname) : fname;
}
void LoadCofList() { if (!cofList.empty()) return;
    cofList.clear();
    std::wstring fPath = GetExeFilePharm(L"colegios_farmacia.txt");
    std::ifstream f(fPath, std::ios::binary);
    if (!f.is_open()) {
        if (false) { std::ofstream out(fPath, std::ios::binary);
        if (out.is_open()) {
            out << "01,alava,araba,vitoria,gasteiz,llodio,amurrio|COF Álava|https://cofalava.org\n";
            out << "48,bizkaia,vizcaya,bilbao,barakaldo,getxo|COF Bizkaia|https://cofbizkaia.eus\n";
            out << "20,gipuzkoa,guipuzcoa,donostia,san sebastian,irun|COF Gipuzkoa|https://cofgipuzkoa.com\n";
            out << "31,navarra,nafarroa,pamplona,iruna,tudela|COF Navarra|https://cofnavarra.com\n";
            out << "28,madrid,alcala,mostoles,getafe|COF Madrid|https://cofm.es\n";
            out << "08,barcelona,hospitalet,badalona,terrassa,sabadell|COF Barcelona|https://cofb.org\n";
            out << "46,valencia,gandia,torrent,paterna|COF Valencia|https://micof.es\n";
            out << "41,sevilla,dos hermanas,alcala de guadaira|COF Sevilla|https://farmaceuticosdesevilla.es\n";
            out << "50,zaragoza,calatayud|COF Zaragoza|https://cofzaragoza.org\n";
            out << "39,cantabria,santander,torrelavega|COF Cantabria|https://cofcantabria.org\n";
            out << "33,asturias,oviedo,gijon,aviles|COF Asturias|https://farmasturias.org\n";
            out << "26,rioja,logrono,calahorra|COF La Rioja|https://coflarioja.org\n";
            out << "09,burgos,miranda de ebro,aranda|COF Burgos|https://cofburgos.com\n";
            out << "47,valladolid|COF Valladolid|https://cofvalladolid.com\n";
            out << "29,malaga,marbella,fuengirola|COF Málaga|https://icofma.es\n";
            out << "03,alicante,elche,benidorm|COF Alicante|https://cofalicante.com\n";
            out << "30,murcia,cartagena,lorca|COF Murcia|https://cofrm.com\n";
            out << "15,coruna,santiago,ferrol|COF A Coruña|https://cofc.es\n";
            out << "36,pontevedra,vigo|COF Pontevedra|https://cofpo.org\n";
            out << "35,las palmas|COF Las Palmas|https://coflp.org\n";
            out << "38,tenerife|COF S.C. Tenerife|https://coftenerife.org\n";
            out << "07,baleares,balears,palma,ibiza|COF Illes Balears|https://cofib.es\n";
        }
        f.open(fPath, std::ios::binary);
    }

    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t s1 = line.find('|');
        size_t s2 = (s1 != std::string::npos) ? line.find('|', s1 + 1) : std::string::npos;
        if (s1 != std::string::npos && s2 != std::string::npos) {
            std::wstring kw = NormalizeLower(TrimPharm(Utf8ToWidePharm(line.substr(0, s1))));
            std::wstring name = TrimPharm(Utf8ToWidePharm(line.substr(s1 + 1, s2 - s1 - 1)));
            std::wstring url = TrimPharm(Utf8ToWidePharm(line.substr(s2 + 1)));
            if (!name.empty() && !url.empty()) {
                cofList.push_back({ kw, name, url });
            }
        }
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
            std::wstring token = TrimPharm((comma == std::wstring::npos) ? kws.substr(start) : kws.substr(start, comma - start));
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
    std::wstring homeClean = TrimPharm(homeAddress);
    if (homeClean.empty()) {
        MessageBoxW(NULL, L"Fija primero tu direcci\u00F3n de Casa (con ciudad o c\u00F3digo postal) en 'Alarmas...' para detectar autom\u00E1ticamente tu Colegio Oficial.", L"Falta direcci\u00F3n de Casa", MB_OK | MB_ICONINFORMATION);
        return;
    }

    int idx = DetectCofIndexFromAddress(homeClean);
    if (idx >= 0 && idx < (int)cofList.size()) {
        ShowMapWebView(hMainWnd, cofList.at(idx).url, -1, true);
    } else {
        std::wstring url = L"https://google.com" + UrlEncodePharm(L"farmacias de guardia hoy " + homeClean);
        ShowMapWebView(hMainWnd, url, -1, true);
    }
}

void LoadFavoritePharmacies() {
    if (LoadAllFromJsonFile()) return;
    std::ifstream f(GetExeFilePharm(L"farmacias_fav.txt"), std::ios::binary);
    if (!f.is_open()) return;
    std::string line;
    if (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        favPharmacy = TrimPharm(Utf8ToWidePharm(line));
    }
    if (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        favGuardPharmacy = TrimPharm(Utf8ToWidePharm(line));
    }
}

void SaveFavoritePharmacies() {
    SaveAllToJsonFile();
    return;
    std::ofstream f(GetExeFilePharm(L"farmacias_fav.txt"), std::ios::binary);
    if (!f.is_open()) return;
    f << WideToUtf8Pharm(favPharmacy) << "\n";
    f << WideToUtf8Pharm(favGuardPharmacy) << "\n";
}

void OpenPharmacyFinder(bool onlyOpen, bool byTransit) {
    LoadFavoritePharmacies();
    std::wstring homeClean = TrimPharm(homeAddress);
    std::wstring url = L"https://";
    url += L"www.";
    url += L"google.";
    url += L"com/maps/";

    if (!homeClean.empty()) {
        const wchar_t* modeCode = byTransit ? L"data=!4m2!4m1!3e3" : L"data=!4m2!4m1!3e2";
        std::wstring destQuery = onlyOpen
            ? (L"farmacia abierta ahora cerca de " + homeClean)
            : (L"farmacia cerca de " + homeClean);
        url += L"dir/" + UrlEncodePharm(homeClean) + L"/" + UrlEncodePharm(destQuery) + L"/" + modeCode;
    } else {
        std::wstring q = onlyOpen ? L"farmacias abiertas ahora cercanas" : L"farmacias cercanas";
        url += L"search/" + UrlEncodePharm(q);
    }

    ShowMapWebView(hMainWnd, url, -1, true);
}

void OpenFavoritePharmacyRoute(bool isGuard, bool byTransit) {
    LoadFavoritePharmacies();
    std::wstring target = isGuard ? TrimPharm(favGuardPharmacy) : TrimPharm(favPharmacy);
    if (target.empty()) {
        OpenPharmacyConfigWindow(NULL);
        return;
    }

    std::wstring homeClean = TrimPharm(homeAddress);
    std::wstring url = L"https://";
    url += L"www.";
    url += L"google.";
    url += L"com/maps/dir/";
    const wchar_t* modeCode = byTransit ? L"data=!4m2!4m1!3e3" : L"data=!4m2!4m1!3e2";
    url += (homeClean.empty() ? L"" : UrlEncodePharm(homeClean)) + L"/" + UrlEncodePharm(target) + L"/" + modeCode;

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
            favPharmacy = TrimPharm(b1);
            favGuardPharmacy = TrimPharm(b2);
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
    (void)parent;
    if (hPharmCfgWnd && !IsWindow(hPharmCfgWnd)) hPharmCfgWnd = NULL;
    if (!hPharmCfgWnd) {
        hPharmCfgWnd = CreateWindowExW(0, L"PharmacyConfigWndClass", L"Configurar Farmacias y Colegios",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            CW_USEDEFAULT, CW_USEDEFAULT, 475, 225, NULL, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hPharmCfgWnd, SW_SHOW);
        UpdateWindow(hPharmCfgWnd);
    } else {
        ShowWindow(hPharmCfgWnd, SW_RESTORE);
        SetForegroundWindow(hPharmCfgWnd);
    }
}

