#include "updater.h"
#include "version.h"
#include "tv_cast.h"
#include "dlna_cast.h"
#include "pharmacy_finder.h"
#include "options_window.h"
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#include "group_editor.h"
#include "map_viewer.h"
#include <windows.h>
#include <fstream>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#include <commdlg.h>
#include <string>
#include <thread>
#include <cstdio>
#include <algorithm>
#include "alarm_manager.h"
#include "audio_ui.h"

static void BootLog(const wchar_t* msg)
{
    wchar_t p[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, p, MAX_PATH);
    std::wstring s(p);
    size_t k = s.find_last_of(L"\\/");
    s = (k == std::wstring::npos ? std::wstring(L"") : s.substr(0, k + 1)) + L"startup.log";
    FILE* fp = nullptr;
    if(_wfopen_s(&fp, s.c_str(), L"a, ccs=UTF-8")==0 && fp) {
        SYSTEMTIME st; GetLocalTime(&st);
        fwprintf(fp, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] [v%s] %s\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, GetCurrentExeVersion().c_str(), msg);
        fclose(fp);
    }
}

static void BootLog(const char* msg)
{
    if (!msg) return;
    int len = MultiByteToWideChar(CP_UTF8, 0, msg, -1, NULL, 0);
    if (len > 0) {
        std::vector<wchar_t> wbuf(len, 0);
        MultiByteToWideChar(CP_UTF8, 0, msg, -1, wbuf.data(), len);
        BootLog(wbuf.data());
    }
}
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comdlg32.lib")

const ULONGLONG MAX_ALARM_DURATION_MS = 5ULL * 60ULL * 1000ULL;

int activeRingingIndex = -1;
std::wstring activeAlertText = L"";
ULONGLONG activeMaxDurationMs = MAX_ALARM_DURATION_MS;

int ringTicks = 0;
ULONGLONG alarmStartTime = 0;
ULONGLONG alarmTvOffTimer = 0;
ULONGLONG testStartTime = 0;
int lastTriggeredMinute = -1;
int lastTriggeredHour = -1;
bool isTestingSound = false;

HWND hMainWnd = NULL;
#define WM_TRAYICON     (WM_USER + 50)
#define ID_TRAY_ICON    1001
#define ID_TRAY_OPEN    1002
#define ID_TRAY_EXIT    1003
#define ID_TRAY_OPTIONS 1004
#define ID_TRAY_STOP    1005

NOTIFYICONDATAW nid = {};
bool trayAdded = false;

void AddTrayIcon(HWND hwnd) {
    if (trayAdded) return;
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    HICON hPill = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(101));
    nid.hIcon = hPill ? hPill : LoadIcon(NULL, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"Reloj y Alarma Digital (" APP_GIT_VERSION L")");
    Shell_NotifyIconW(NIM_ADD, &nid);
    trayAdded = true;
}

void RemoveTrayIcon() {
    if (!trayAdded) return;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayAdded = false;
}

void RestoreFromTray(HWND hwnd) {
    if (IsIconic(hwnd) || !IsWindowVisible(hwnd)) {
        if (!optServerMode) ShowWindow(hwnd, SW_RESTORE);
    }
    if (!optServerMode) SetForegroundWindow(hwnd);
}

void BringAlarmToFrontMaximized(HWND hwnd) {
    ShowWindow(hwnd, SW_MAXIMIZE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    if (!optServerMode) SetForegroundWindow(hwnd);
}

void ClearAlarmTopMost(HWND hwnd) {
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
HWND hBtnManage, hBtnPharm, hBtnOptions, hBtnStopBig, hBtnRouteBig;

#define ID_BTN_MANAGE   101
#define ID_BTN_FONT     102
#define ID_COMBO_SOUND  103
#define ID_BTN_AUDIO    104
#define ID_BTN_TEST     105
#define ID_BTN_STOPBIG  106
#define ID_BTN_ROUTEBIG 107
#define ID_BTN_OPTIONS  108
#define ID_BTN_PHARM    109

static void ShowEmbeddedCitaMapOnMain(HWND hwnd, int alarmIdx) {

    if (alarmIdx < 0 || alarmIdx >= (int)alarms.size()) return;
    const auto& a = alarms[ alarmIdx ];
    if (a.type != 1 || a.destination.empty()) {
        HideEmbeddedRouteMap();
        return;
    }
    RECT rc;
    GetClientRect(hwnd, &rc);
    int W = (rc.right > 100) ? rc.right : GetSystemMetrics(SM_CXSCREEN);
    int H = (rc.bottom > 100) ? rc.bottom : GetSystemMetrics(SM_CYSCREEN);
    int margin = 20;
    int usableH = H - margin - 55;
    int mapW = (std::max)(340, (int)((W - 2 * margin) * 0.48));
    RECT mapRect = { margin, margin, margin + mapW, usableH - 75 };

    std::wstring url = BuildTransitUrlForAlarm(a.destination, a.hour, a.minute, a.year, a.month, a.day);
    ShowEmbeddedRouteMap(hwnd, mapRect, url, alarmIdx);
}
void TriggerTestAlarm(int alarmIndex) {
    if (alarmIndex < 0 || alarmIndex >= (int)alarms.size()) return;
    isTestingSound = false;
    activeRingingIndex = alarmIndex;

    wchar_t buf[512] = {};
    if (alarms[ alarmIndex ].type == 1) {
        swprintf(buf, 512, L"Cita en %s a las %02d:%02d\n%s",
            alarms[ alarmIndex ].destination.c_str(), alarms[ alarmIndex ].hour, alarms[ alarmIndex ].minute, alarms[ alarmIndex ].message.c_str());
    } else {
        swprintf(buf, 512, L"%02d:%02d\n%s",
            alarms[ alarmIndex ].hour, alarms[ alarmIndex ].minute, alarms[ alarmIndex ].message.c_str());
    }

    activeAlertText = buf;
    activeMaxDurationMs = 5ULL * 60ULL * 1000ULL;
    ringTicks = 0;
    alarmStartTime = GetTickCount64();

    TriggerTvAlarmCast(alarmIndex, activeAlertText);
    if (!optServerMode) {
        BringAlarmToFrontMaximized(hMainWnd);
        ShowWindow(hBtnStopBig, SW_SHOW);
        if (alarms[ alarmIndex ].type == 1) ShowEmbeddedCitaMapOnMain(hMainWnd, alarmIndex);
        if (alarms[ alarmIndex ].soundMode == 2 && !alarms[ alarmIndex ].soundPath.empty()) StartCustomAudioFile(alarms[ alarmIndex ].soundPath);
    }
    InvalidateRect(hMainWnd, NULL, FALSE);
}
static void DrawNextCitaWarningsTopBar(HDC memDC, int W, int margin, int topBarH, const SYSTEMTIME& st) {
    int bestIdx = -1;
    long long bestScore = 999999999999LL;

    for (int i = 0; i < (int)alarms.size(); ++i) {
        const auto& a = alarms[ i ];
        if (!a.enabled || a.deleted || a.type != 1) continue;
        long long dateKey = (a.year > 2000)
            ? ((long long)a.year * 100000000LL + a.month * 1000000LL + a.day * 10000LL + a.hour * 100 + a.minute)
            : ((long long)st.wYear * 100000000LL + st.wMonth * 1000000LL + st.wDay * 10000LL + a.hour * 100 + a.minute);
        long long todayMinKey = (long long)st.wYear * 100000000LL + st.wMonth * 1000000LL + st.wDay * 10000LL;
        if (dateKey >= todayMinKey && dateKey < bestScore) {
            bestScore = dateKey;
            bestIdx = i;
        }
    }

    RECT barR = { margin, margin, W - margin, margin + topBarH };
    DrawBox(memDC, barR, RGB(24, 28, 38), RGB(70, 105, 155));

    if (bestIdx < 0) {
        DrawCenteredText(memDC, barR, L"Sin citas pr\u00F3ximas programadas", 15, RGB(145, 160, 185), false);
        return;
    }

    const auto& c = alarms[ bestIdx ];
    bool isToday = (c.year <= 2000) || (c.year == st.wYear && c.month == st.wMonth && c.day == st.wDay);
    bool isPastDay = (c.year > 2000) && ((c.year * 10000 + c.month * 100 + c.day) < (st.wYear * 10000 + st.wMonth * 100 + st.wDay));
    int nowMins = st.wHour * 60 + st.wMinute;
    int citaMins = c.hour * 60 + c.minute;

    int offsets[ 4 ] = { 60, 45, 30, 0 };
    const wchar_t* labels[ 4 ] = { L"1h antes", L"Preparar", L"Salir", L"Cita" };

    int cols = 5;
    int colW = (barR.right - barR.left - 16) / cols;

    // Columna 0: Fecha y destino de la cita
    wchar_t headTxt[128] = {};
    if (c.year > 2000) {
        swprintf(headTxt, 128, L"Cita %02d/%02d/%04d: %s", c.day, c.month, c.year, c.destination.empty() ? c.message.c_str() : c.destination.c_str());
    } else {
        swprintf(headTxt, 128, L"Cita hoy: %s", c.destination.empty() ? c.message.c_str() : c.destination.c_str());
    }
    RECT rHead = { barR.left + 8, barR.top + 2, barR.left + 8 + colW, barR.bottom - 2 };
    DrawCenteredText(memDC, rHead, headTxt, 14, RGB(255, 220, 100), false);

    // Columnas 1..4: Cada aviso (en ROJO si ya saltó / pasó su hora)
    for (int k = 0; k < 4; ++k) {
        int warnMins = (citaMins - offsets[ k ] + 1440) % 1440;
        int wh = warnMins / 60;
        int wm = warnMins % 60;
        bool alreadyFired = isPastDay || (isToday && (nowMins > warnMins || (nowMins == warnMins && st.wSecond > 0)));

        wchar_t slotTxt[64] = {};
        swprintf(slotTxt, 64, L"%s: %02d:%02d%s", labels[ k ], wh, wm, alreadyFired ? L" (Ya salt\u00F3)" : L"");

        RECT rSlot = { barR.left + 8 + (k + 1) * colW, barR.top + 2, barR.left + 8 + (k + 2) * colW, barR.bottom - 2 };
        COLORREF col = alreadyFired ? RGB(255, 75, 75) : RGB(120, 230, 150);
        DrawCenteredText(memDC, rSlot, slotTxt, 14, col, false);
    }
}
static std::wstring BuildWeeklySummaryText() {
    std::vector<int> idxList;
    for (int i = 0; i < (int)alarms.size(); ++i) {
        if (alarms[ i ].enabled && !alarms[ i ].deleted) idxList.push_back(i);
    }
    if (idxList.empty()) {
        return L"PR\u00D3XIMAS ALARMAS (SEMANA)\n(Ninguna alarma activa)";
    }
    std::sort(idxList.begin(), idxList.end(), [](int a, int b) {
        return (alarms[ a ].hour * 60 + alarms[ a ].minute) < (alarms[ b ].hour * 60 + alarms[ b ].minute);
    });

    std::wstring out = L"PR\u00D3XIMAS ALARMAS (SEMANA)";
    int maxShow = (std::min)(5, (int)idxList.size());
    for (int k = 0; k < maxShow; ++k) {
        const auto& a = alarms[ idxList[ k ] ];
        const wchar_t* tag = (a.type == 1) ? L"Cita" : ((a.type == 2) ? L"Med." : L"Alarma");
        std::wstring label = (a.type == 1 && !a.destination.empty()) ? a.destination : a.message;
        if (label.size() > 26) label = label.substr(0, 24) + L"..";

        wchar_t line[128] = {};
        swprintf(line, 128, L"\n%02d:%02d [%s] %s", a.hour, a.minute, tag, label.c_str());
        out += line;
    }
    if ((int)idxList.size() > maxShow) {
        wchar_t more[64] = {};
        swprintf(more, 64, L"\n... y %d m\u00E1s", (int)idxList.size() - maxShow);
        out += more;
    }
    return out;
}
void RepositionMainControls(int width, int height) {
    int barY = height - 42;
    if (barY < 50) barY = 50;

    MoveWindow(hBtnManage, 20, barY, 120, 28, TRUE);
    MoveWindow(hBtnPharm, 150, barY, 120, 28, TRUE);
    MoveWindow(hBtnOptions, 280, barY, 110, 28, TRUE);

    int btnW = (std::min)(420, width - 40);
    int startX = (width - btnW) / 2;
    int btnY = height - 65 - 55;

    MoveWindow(hBtnStopBig, startX, btnY, btnW, 60, TRUE);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        SetTimer(hwnd, 1, 500, NULL);
        BootLog("WM_CREATE: bandeja, luego cargando alarmas");
        AddTrayIcon(hwnd);
        LoadConfigAndAlarms();
        BootLog("WM_CREATE: alarmas cargadas"); CheckAdbAuthAsync(); SetTimer(hwnd, 909, 30000, NULL);

        hBtnManage = CreateWindowW(L"BUTTON", L"Alarmas...",
            WS_VISIBLE | WS_CHILD, 20, 360, 120, 28, hwnd, (HMENU)ID_BTN_MANAGE, NULL, NULL);

        hBtnPharm = CreateWindowW(L"BUTTON", L"Farmacias",
            WS_VISIBLE | WS_CHILD, 150, 360, 120, 28, hwnd, (HMENU)ID_BTN_PHARM, NULL, NULL);

        hBtnOptions = CreateWindowW(L"BUTTON", L"Opciones...",
            WS_VISIBLE | WS_CHILD, 280, 360, 110, 28, hwnd, (HMENU)ID_BTN_OPTIONS, NULL, NULL);

        HFONT hBtnFontBig = CreateFontW(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        hBtnStopBig = CreateWindowW(L"BUTTON", L"DETENER ALARMA",
            WS_CHILD, 40, 260, 280, 60, hwnd, (HMENU)ID_BTN_STOPBIG, NULL, NULL);
        SendMessageW(hBtnStopBig, WM_SETFONT, (WPARAM)hBtnFontBig, TRUE);

        hBtnRouteBig = NULL;

        break;
    }

    case WM_SIZE: {
        if (wParam == SIZE_MINIMIZED) {
            if (optMinimizeToTray) {
                ShowWindow(hwnd, SW_HIDE);
            }
            break;
        }
        RepositionMainControls(LOWORD(lParam), HIWORD(lParam));
        if (activeRingingIndex >= 0 && activeRingingIndex < (int)alarms.size() && alarms[ activeRingingIndex ].type == 1) ShowEmbeddedCitaMapOnMain(hwnd, activeRingingIndex);
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_CLOSE: {
        if (optMinimizeToTray) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        RemoveTrayIcon();
        DestroyWindow(hwnd);
        return 0;
    }

    case WM_TRAYICON: {
        if (lParam == WM_LBUTTONDBLCLK) {
            BringAlarmToFrontMaximized(hwnd);
        } else if (lParam == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            HMENU hMenu = CreatePopupMenu();
            if (activeRingingIndex >= 0) {
                AppendMenuW(hMenu, MF_STRING | MF_BOLD, ID_TRAY_STOP, L"\u23F9 Detener alarma");
                AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
            }
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_OPEN, L"Abrir Reloj");
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_OPTIONS, L"Opciones...");
            AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_EXIT, L"Salir del programa");
            if (!optServerMode) SetForegroundWindow(hwnd);
            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(hMenu);
            if (cmd == ID_TRAY_STOP) {
                if (activeRingingIndex >= 0) {
                    if (g_tvWasOffBeforeAlarm && optTurnOffTvAfterAlarm) {
                        alarmTvOffTimer = GetTickCount64() + 300000;
                        g_tvWasOffBeforeAlarm = false;
                    }
                    activeRingingIndex = -1;
                    ringTicks = 0;
                    StopCustomAudio(); StopTvAlarmCast();
                    ShowWindow(hBtnStopBig, SW_HIDE);
                    ClearAlarmTopMost(hwnd);
                    HideEmbeddedRouteMap();
                    if (optServerMode) ShowWindow(hwnd, SW_HIDE);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (cmd == ID_TRAY_OPEN) {
                if (optServerMode) {
                    MessageBoxW(hwnd, L"Est\u00E1s en Modo Servidor (la ventana del reloj est\u00E1 oculta).\n\nDesactiva 'Modo Servidor (solo TV)' en Opciones para volver a ver el reloj.", L"Modo Servidor", MB_OK | MB_ICONINFORMATION);
                } else {
                    BringAlarmToFrontMaximized(hwnd);
                }
            } else if (cmd == ID_TRAY_OPTIONS) {
                RestoreFromTray(hwnd);
                OpenOptionsWindow(hwnd);
            } else if (cmd == ID_TRAY_EXIT) {
                RemoveTrayIcon();
                DestroyWindow(hwnd);
            }
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == ID_BTN_PHARM) {
            OpenPharmacyFinder(false, false);
        }
        else if (id == ID_BTN_OPTIONS) {
            OpenOptionsWindow(hwnd);
        }
        else if (id == ID_BTN_MANAGE) {
            OpenAlarmManagerWindow(hwnd);
        }
        else if (id == ID_BTN_STOPBIG) {
            if (g_tvWasOffBeforeAlarm && optTurnOffTvAfterAlarm) {
                alarmTvOffTimer = GetTickCount64() + 300000; // 5 minutos
                g_tvWasOffBeforeAlarm = false;
            }
            activeRingingIndex = -1;
            ringTicks = 0;
            StopCustomAudio(); StopTvAlarmCast();
            ShowWindow(hBtnStopBig, SW_HIDE);
            ClearAlarmTopMost(hwnd);
            HideEmbeddedRouteMap();
            if (optServerMode) ShowWindow(hwnd, SW_HIDE);
        }
        else if (id == ID_BTN_ROUTEBIG) {
            if (activeRingingIndex >= 0 && activeRingingIndex < (int)alarms.size()) {
                const auto& ca = alarms[ activeRingingIndex ]; OpenGoogleMapsTransitRoute(ca.destination, ca.hour, ca.minute, activeRingingIndex, ca.year, ca.month, ca.day);
            }
        }
        else if (id == ID_BTN_FONT) {
            CHOOSEFONTW cf = { sizeof(CHOOSEFONTW) };
            LOGFONTW lf = {};
            wcscpy_s(lf.lfFaceName, currentFontName.c_str());
            cf.hwndOwner = hwnd;
            cf.lpLogFont = &lf;
            cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
            if (ChooseFontW(&cf)) {
                currentFontName = lf.lfFaceName;
            }
        }

        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_TIMER: {
        if (wParam == 909) { CheckAdbAuthAsync(); break; }
        if (alarmTvOffTimer > 0 && GetTickCount64() >= alarmTvOffTimer) {
            alarmTvOffTimer = 0;
            if (!optTvName.empty()) {
                std::thread([]() { TvStandbyByAdb(optTvName); }).detach();
            }
        } if (wParam == 808) { KillTimer(hwnd, 808); CheckGitHubUpdatesAsync(hwnd, true); break; }
        if (wParam == 707) { KillTimer(hwnd, 707); CaptureEmbeddedRouteToTv(); break; }
        SYSTEMTIME st;
        GetLocalTime(&st);

        if (activeRingingIndex == -1 && st.wSecond == 0) {
            if (lastTriggeredHour != st.wHour || lastTriggeredMinute != st.wMinute) {
                int nowMins = st.wHour * 60 + st.wMinute;

                for (size_t i = 0; i < alarms.size(); ++i) {
                    if (!alarms[ i ].enabled || alarms[ i ].deleted) continue;

                    int alarmMins = alarms[ i ].hour * 60 + alarms[ i ].minute;
                    int diff = (alarmMins - nowMins + 1440) % 1440;

                    bool trigger = false;
                    wchar_t buf[ 512 ] = {};
                    ULONGLONG duration = MAX_ALARM_DURATION_MS;

                    if ((alarms[ i ].type == 0 || alarms[ i ].type == 2) && diff == 0) {
                        trigger = true;
                        swprintf(buf, 512, L"%02d:%02d\n%s", alarms[ i ].hour, alarms[ i ].minute, alarms[ i ].message.c_str());
                        duration = (ULONGLONG)optAlarmDurationMins * 60ULL * 1000ULL;
                    }
                    else if (alarms[ i ].type == 1 && (alarms[ i ].year <= 2000 || (alarms[ i ].year == st.wYear && alarms[ i ].month == st.wMonth && alarms[ i ].day == st.wDay))) {
                        if (diff == 60) {
                            trigger = true;
                            swprintf(buf, 512, L"Cita en %s a las %02d:%02d", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        } else if (diff == 45) {
                            trigger = true;
                            swprintf(buf, 512, L"Tendr\u00EDas que prepararte\n(Cita en %s a las %02d:%02d)", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        } else if (diff == 30) {
                            trigger = true;
                            swprintf(buf, 512, L"Ve saliendo\n(Cita en %s a las %02d:%02d)", alarms[ i ].message.c_str(), alarms[ i ].hour, alarms[ i ].minute);
                            duration = 60ULL * 1000ULL;
                        }
                    }

                    if (trigger) {
                        activeRingingIndex = (int)i;
                        activeAlertText = buf;
                        activeMaxDurationMs = duration;
                        ringTicks = 0;
                        alarmStartTime = GetTickCount64();
                        lastTriggeredHour = st.wHour;
                        lastTriggeredMinute = st.wMinute;
                        TriggerTvAlarmCast((int)i, activeAlertText);
                        if (!optServerMode) {
                            BringAlarmToFrontMaximized(hwnd);
                            ShowWindow(hBtnStopBig, SW_SHOW);
                            if (alarms[ i ].type == 1) {  ShowEmbeddedCitaMapOnMain(hwnd, (int)i); }
                            if (alarms[ i ].soundMode == 2 && !alarms[ i ].soundPath.empty()) StartCustomAudioFile(alarms[ i ].soundPath);
                        }
                        break;
                    }
                }
            }
        }

        if (activeRingingIndex != -1 && (GetTickCount64() - alarmStartTime >= activeMaxDurationMs)) {
            if (g_tvWasOffBeforeAlarm && optTurnOffTvAfterAlarm) {
                alarmTvOffTimer = GetTickCount64() + 300000; // 5 minutos
                g_tvWasOffBeforeAlarm = false; // Resetear para que no se repita
            }
            activeRingingIndex = -1;
            ringTicks = 0;
            StopCustomAudio(); StopTvAlarmCast();
            ShowWindow(hBtnStopBig, SW_HIDE);
            ClearAlarmTopMost(hwnd);
            HideEmbeddedRouteMap();
            if (optServerMode) ShowWindow(hwnd, SW_HIDE);
        }

        if (!optServerMode && activeRingingIndex >= 0 && activeRingingIndex < (int)alarms.size()) {
            PlayAlarmStepMode(ringTicks++, alarms[ activeRingingIndex ].soundMode, alarms[ activeRingingIndex ].soundPath);
        }

        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT clientRect;
        GetClientRect(hwnd, &clientRect);
        int W = clientRect.right;
        int H = clientRect.bottom;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBitmap = CreateCompatibleBitmap(hdc, W, H);
        HBITMAP oldBitmap = (HBITMAP)SelectObject(memDC, memBitmap);

        bool isRinging = (activeRingingIndex >= 0 && activeRingingIndex < (int)alarms.size());

        HBRUSH bgBrush = CreateSolidBrush(isRinging ? RGB(150, 15, 15) : RGB(18, 18, 22));
        FillRect(memDC, &clientRect, bgBrush);
        DeleteObject(bgBrush);

        int margin = 20;
        int bottomBarHeight = 55;
        int usableH = H - margin - bottomBarHeight;
        if (usableH < 100) usableH = 100;

        if (isRinging) {
            bool hasCitaMap = (alarms[ activeRingingIndex ].type == 1 && !alarms[ activeRingingIndex ].destination.empty());
            int mapW = hasCitaMap ? (std::max)(340, (int)((W - 2 * margin) * 0.48)) : 0;
            int boxLeft = hasCitaMap ? (margin + mapW + 14) : margin;

            RECT alertBox = { boxLeft, margin, W - margin, usableH - 75 };
            DrawBox(memDC, alertBox, RGB(180, 20, 20), RGB(255, 230, 80));

            const auto& groups = alarms[ activeRingingIndex ].medGroups;
            if (groups.empty()) {
                RECT textArea = { alertBox.left + 20, alertBox.top + 15, alertBox.right - 20, alertBox.bottom - 15 };
                int alertFontSize = (std::max)(32, (std::min)(usableH / 6, W / 13));
                DrawCenteredText(memDC, textArea, activeAlertText, alertFontSize, RGB(255, 255, 255), true);
            } else {
                int boxH = alertBox.bottom - alertBox.top;
                int textH = (int)(boxH * 0.30);
                RECT textArea = { alertBox.left + 15, alertBox.top + 8, alertBox.right - 15, alertBox.top + textH };
                int alertFontSize = (std::max)(24, (std::min)(textH / 2, W / 16));
                DrawCenteredText(memDC, textArea, activeAlertText, alertFontSize, RGB(255, 255, 255), true);

                int areaTop = alertBox.top + textH + 6;
                int areaBottom = alertBox.bottom - 10;
                int availH = areaBottom - areaTop;
                int count = (int)groups.size();
                int gapCol = 14;
                int totalW = (alertBox.right - alertBox.left - 24) - gapCol * (count - 1);
                int colW = totalW / count;

                if (availH > 40 && colW > 40) {
                    Gdiplus::Graphics graphics(memDC);
                    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

                    auto drawFit = [&](const std::wstring& path, int rx, int ry, int rw, int rh) {
                        if (path.empty() || rw <= 10 || rh <= 10) return;
                        std::wstring fullP = path;
                        if (path.find(L':') == std::wstring::npos && path.find(L"\\\\") != 0) {
                            wchar_t ep[MAX_PATH] = L"";
                            GetModuleFileNameW(NULL, ep, MAX_PATH);
                            std::wstring d(ep);
                            size_t sp = d.find_last_of(L"\\/");
                            if (sp != std::wstring::npos) fullP = d.substr(0, sp + 1) + path;
                        }
                        Gdiplus::Image img(fullP.c_str());
                        if (img.GetLastStatus() == Gdiplus::Ok && img.GetWidth() > 0 && img.GetHeight() > 0) {
                            double sc = (std::min)((double)rw / img.GetWidth(), (double)rh / img.GetHeight());
                            int dw = (int)(img.GetWidth() * sc);
                            int dh = (int)(img.GetHeight() * sc);
                            graphics.DrawImage(&img, rx + (rw - dw) / 2, ry + (rh - dh) / 2, dw, dh);
                        }
                    };

                    for (int gIdx = 0; gIdx < count; ++gIdx) {
                        int colX = alertBox.left + 12 + gIdx * (colW + gapCol);
                        RECT colBox = { colX, areaTop, colX + colW, areaBottom };
                        DrawBox(memDC, colBox, RGB(140, 15, 15), RGB(255, 210, 100));

                        int topOffset = areaTop + 6;
                        if (!groups[ gIdx ].name.empty()) {
                            RECT titleR = { colX + 6, topOffset, colX + colW - 6, topOffset + 48 };
                            DrawCenteredText(memDC, titleR, groups[ gIdx ].name, 36, RGB(255, 245, 100), false);
                            topOffset += 52;
                        }

                        const auto& pList = groups[ gIdx ].photos;
                        int pCount = (int)pList.size();
                        if (pCount > 0) {
                            int innerW = colW - 12;
                            int innerH = (areaBottom - 6) - topOffset - 6 * (pCount - 1);
                            int slotH = (std::max)(20, innerH / pCount);
                            for (int p = 0; p < pCount; ++p) {
                                drawFit(pList[ p ], colX + 6, topOffset + p * (slotH + 6), innerW, slotH);
                            }
                        }
                    }
                }
            }
        } else {
            SYSTEMTIME st;
            GetLocalTime(&st);

            int topStripH = 34;
            DrawNextCitaWarningsTopBar(memDC, W, margin, topStripH, st);

            int clockTopY = margin + topStripH + 10;
            int clockUsableH = usableH - (topStripH + 10);

            wchar_t bufH[ 4 ], bufM[ 4 ], bufS[ 4 ];
            swprintf(bufH, 4, L"%02d", st.wHour);
            swprintf(bufM, 4, L"%02d", st.wMinute);
            swprintf(bufS, 4, L"%02d", st.wSecond);

            COLORREF panelColor = RGB(30, 32, 40);
            COLORREF borderColor = RGB(70, 130, 180);

            int gap = 15;
            int totalAvailW = W - 2 * margin - 2 * gap;

            int weeklyW = (int)(totalAvailW * 0.26);
            RECT rectWeekly = { margin, clockTopY, margin + weeklyW, clockTopY + clockUsableH };
            DrawBox(memDC, rectWeekly, RGB(24, 30, 42), RGB(75, 110, 165));

            RECT titleWeekly = { rectWeekly.left + 10, rectWeekly.top + 10, rectWeekly.right - 10, rectWeekly.top + 42 };
            int titleWFont = (std::max)(18, (std::min)(26, weeklyW / 12));
            DrawCenteredText(memDC, titleWeekly, L"PR\u00D3XIMAS ALARMAS", titleWFont, RGB(120, 200, 255), false);

            std::vector<int> idxList;
            for (int i = 0; i < (int)alarms.size(); ++i) {
                if (alarms[ i ].enabled && !alarms[ i ].deleted) idxList.push_back(i);
            }
            std::sort(idxList.begin(), idxList.end(), [](int a, int b) {
                return (alarms[ a ].hour * 60 + alarms[ a ].minute) < (alarms[ b ].hour * 60 + alarms[ b ].minute);
            });

            if (idxList.empty()) {
                RECT emptyR = { rectWeekly.left + 12, rectWeekly.top + 55, rectWeekly.right - 12, rectWeekly.bottom - 12 };
                DrawCenteredText(memDC, emptyR, L"(Ninguna alarma activa)", 20, RGB(150, 165, 185), false);
            } else {
                int listTop = rectWeekly.top + 48;
                int listAvailH = rectWeekly.bottom - 10 - listTop;
                int maxShow = (std::min)(5, (int)idxList.size());
                int itemGap = 8;
                int itemH = (listAvailH - itemGap * (maxShow - 1)) / maxShow;

                for (int k = 0; k < maxShow; ++k) {
                    const auto& a = alarms[ idxList[ k ] ];
                    int y0 = listTop + k * (itemH + itemGap);
                    RECT itemBox = { rectWeekly.left + 10, y0, rectWeekly.right - 10, y0 + itemH };
                    DrawBox(memDC, itemBox, RGB(32, 40, 56), RGB(65, 95, 140));

                    const wchar_t* tag = (a.type == 1) ? L"CITA" : ((a.type == 2) ? L"MEDICINA" : L"ALARMA");
                    COLORREF tagColor = (a.type == 1) ? RGB(255, 215, 90) : ((a.type == 2) ? RGB(110, 235, 150) : RGB(130, 205, 255));

                    wchar_t line1[64] = {};
                    if (a.type == 1 && a.year > 2000) swprintf(line1, 64, L"%02d/%02d %02d:%02d \u2022 %s", a.day, a.month, a.hour, a.minute, tag); else swprintf(line1, 64, L"%02d:%02d  \u2022  %s", a.hour, a.minute, tag);

                    std::wstring line2 = (a.type == 1 && !a.destination.empty()) ? a.destination : a.message;

                    int halfH = itemH / 2;
                    RECT rLine1 = { itemBox.left + 8, itemBox.top + 4, itemBox.right - 8, itemBox.top + halfH };
                    RECT rLine2 = { itemBox.left + 8, itemBox.top + halfH, itemBox.right - 8, itemBox.bottom - 4 };

                    int f1 = (std::max)(18, (std::min)((int)(halfH * 0.72), weeklyW / 11));
                    int f2 = (std::max)(20, (std::min)((int)(halfH * 0.78), weeklyW / 10));

                    DrawCenteredText(memDC, rLine1, line1, f1, tagColor, false);
                    DrawCenteredText(memDC, rLine2, line2, f2, RGB(245, 248, 255), false);
                }
            }

            int clockStartX = margin + weeklyW + gap;
            int clockAvailW = totalAvailW - weeklyW;
            int leftW = (int)(clockAvailW * 0.55);
            int rightX = clockStartX + leftW + gap;
            int rightW = W - margin - rightX;

            int topRightH = (int)((clockUsableH - gap) * 0.52);
            int bottomRightY = clockTopY + topRightH + gap;
            int bottomRightH = (clockTopY + clockUsableH) - bottomRightY;

            RECT rectHora = { clockStartX, clockTopY, clockStartX + leftW, clockTopY + clockUsableH };
            RECT rectMin  = { rightX, clockTopY, rightX + rightW, clockTopY + topRightH };
            RECT rectSeg  = { rightX, bottomRightY, rightX + rightW, clockTopY + clockUsableH };

            DrawBox(memDC, rectHora, panelColor, borderColor);
            DrawBox(memDC, rectMin, panelColor, borderColor);
            DrawBox(memDC, rectSeg, panelColor, borderColor);

            int fontH = (std::min)((int)(clockUsableH * 0.85), (int)(leftW * 0.85));
            int fontM = (std::min)((int)(topRightH * 0.85), (int)(rightW * 0.78));
            int fontS = (std::min)((int)(bottomRightH * 0.88), (int)(rightW * 0.78));

            DrawCenteredText(memDC, rectHora, bufH, fontH, RGB(245, 248, 255));
            DrawCenteredText(memDC, rectMin, bufM, fontM, RGB(100, 200, 255));
            DrawCenteredText(memDC, rectSeg, bufS, fontS, RGB(175, 190, 215));
        }

        if (W > 680) {
            int activeCount = 0;
            for (const auto& a : alarms) if (a.enabled && !a.deleted) activeCount++;
            RECT rectStatus = { 410, H - 42, W - 20, H - 14 };
            wchar_t statusText[ 64 ];
            swprintf(statusText, 64, L"Alarmas activas: %d", activeCount);
            DrawCenteredText(memDC, rectStatus, statusText, 16, activeCount > 0 ? RGB(80, 220, 120) : RGB(140, 140, 140));
        }

        {
            int adbWarn = GetAdbWarnState();
            if (adbWarn != 0) {
                bool blink = ((GetTickCount64() / 600) % 2) == 0;
                RECT rWarn = { 0, 0, W, 22 };
                DrawBox(memDC, rWarn, blink ? RGB(200, 30, 30) : RGB(120, 15, 15), RGB(255, 220, 80));
                DrawCenteredText(memDC, rWarn, adbWarn == 1
                    ? L"ADB SIN AUTORIZAR: acepta la ventana en la TV (Permitir siempre)"
                    : L"TV APAGADA O SIN ADB: enci\u00E9ndela con WOL o activa la depuraci\u00F3n ADB", 14, RGB(255, 255, 255), false);
            }
        }
        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);

        SelectObject(memDC, oldBitmap);
        DeleteObject(memBitmap);
        DeleteDC(memDC);

        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 600;
        mmi->ptMinTrackSize.y = 340;
        return 0;
    }

    case WM_DESTROY:
        RemoveTrayIcon();
        StopCustomAudio(); StopTvAlarmCast(); StopTvAlarmCast();
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        ExitProcess(0); // Forzar cierre total (hilos detach)
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    BootLog("==========================================");
    BootLog("Version del programa iniciada: " APP_GIT_VERSION);
    BootLog("==========================================");
    BootLog("1 - main entered");

    BootLog("1 - WinMain entered");

    HANDLE hSingleMutex = CreateMutexW(NULL, TRUE, L"Local\\RelojAlarmaDigital_SingleInstance_Mutex");
    if (hSingleMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        BootLog("2 - YA HAY OTRA INSTANCIA, saliendo");
        HWND hExisting = FindWindowW(L"DigitalClockWindowClass", NULL);
        if (hExisting) {
            ShowWindow(hExisting, SW_SHOW);
            ShowWindow(hExisting, SW_RESTORE);
            SetForegroundWindow(hExisting);
        }
        CloseHandle(hSingleMutex);
        return 0;
    }
    BootLog("3 - mutex OK");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
    BootLog("4 - gdiplus OK");
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"DigitalClockWindowClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);

    
    BootLog("5 - registrando clases");
    RegisterAlarmManagerClass(hInstance);
    RegisterGroupEditorClass(hInstance);
    RegisterOptionsClass(hInstance);
    RegisterPharmacyConfigClass(hInstance);
    BootLog("6 - cargando opciones");
    LoadOptionsFromFile();
    BootLog("6b - opciones cargadas");
    RegisterMapViewerClass(hInstance);
    BootLog("7 - clases OK, creando ventana");

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT wr = { 0, 0, 740, 430 };
    AdjustWindowRect(&wr, style, FALSE);

    hMainWnd = CreateWindowExW(
        0, L"DigitalClockWindowClass", L"Reloj y Alarma Digital (" APP_GIT_VERSION L")", style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hInstance, NULL
    );

    BootLog(hMainWnd ? "9 - ventana creada" : "9 - FALLO CreateWindowEx");
    if (hMainWnd == NULL) return 0;

    BootLog(optStartMinimized ? "10 - arranque OCULTO (optStartMinimized)" : "10 - mostrando ventana");
    if (optServerMode) {
        ShowWindow(hMainWnd, SW_HIDE);
    } else {
        ShowWindow(hMainWnd, optStartMinimized ? SW_HIDE : nCmdShow);
    }

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}
