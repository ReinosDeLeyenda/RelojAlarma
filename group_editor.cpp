#include "group_editor.h"
#include <gdiplus.h>
#include <commdlg.h>
#include <windowsx.h>
#include <algorithm>
#include <cstdio>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "comdlg32.lib")

static HWND hGeWnd = NULL;
static HWND hNotifyTarget = NULL;
static std::vector<MedGroup>* pOutGroups = nullptr;

static std::vector<std::wstring> trayPhotos;
static std::vector<HWND> groupNameEdits;
static std::vector<HWND> groupDelBtns;
static std::vector<HWND> groupLeftBtns;
static std::vector<HWND> groupRightBtns;
static std::vector<HWND> groupAlarmCombos;
static std::vector<HWND> groupAssignBtns;
static std::vector<HWND> groupUnassignBtns;
static HWND hGeBtnUndo = NULL;
static std::vector<int> visGroupIndices;
static std::vector<int> deletedGroupHistory;

static bool isDragging = false;
static std::wstring dragPhotoPath;
static int dragFromGroup = -1;
static int dragFromPhotoIdx = -1;
static POINT dragCursorPos = { 0, 0 };

#define ID_GE_ADDFILES    301
#define ID_GE_NEWGRP      302
#define ID_GE_SAVE        303
#define ID_GE_UNDO        304
#define ID_GE_EDITBASE    400
#define ID_GE_DELBASE     500
#define ID_GE_LEFTBASE    600
#define ID_GE_RGHTBASE    700
#define ID_GE_COMBOBASE   800
#define ID_GE_ASSIGNBASE  900
#define ID_GE_UNASSGNBASE 1000

static bool AreGroupsEqual(const MedGroup& a, const MedGroup& b) {
    return (a.name == b.name && a.photos == b.photos);
}

static void SyncNamesFromEdits() {
    for (size_t i = 0; i < visGroupIndices.size() && i < groupNameEdits.size(); ++i) { int realIdx = visGroupIndices.at(i);
        if (groupNameEdits.at(i)) {
            wchar_t buf[256] = {};
            GetWindowTextW(groupNameEdits.at(i), buf, 256);
            std::wstring newName = buf;
            if (libraryGroups.at(realIdx).name != newName) {
                for (auto& al : alarms) {
                    for (auto& ag : al.medGroups) {
                        if (AreGroupsEqual(ag, libraryGroups.at(realIdx))) {
                            ag.name = newName;
                        }
                    }
                }
                libraryGroups.at(realIdx).name = newName;
            }
        }
    }
}

static void DestroyDynamicGroupControls() {
    for (HWND h : groupNameEdits) if (h) DestroyWindow(h);
    for (HWND h : groupDelBtns) if (h) DestroyWindow(h);
    for (HWND h : groupLeftBtns) if (h) DestroyWindow(h);
    for (HWND h : groupRightBtns) if (h) DestroyWindow(h);
    for (HWND h : groupAlarmCombos) if (h) DestroyWindow(h);
    for (HWND h : groupAssignBtns) if (h) DestroyWindow(h);
    for (HWND h : groupUnassignBtns) if (h) DestroyWindow(h);
    groupNameEdits.clear();
    groupDelBtns.clear();
    groupLeftBtns.clear();
    groupRightBtns.clear();
    groupAlarmCombos.clear();
    groupAssignBtns.clear();
    groupUnassignBtns.clear();
}

static void UpdateGeUndoButton() {
    if (!hGeBtnUndo) return;
    int delC = 0;
    for (const auto& g : libraryGroups) if (g.deleted) delC++;
    if (delC > 0) {
        wchar_t b[64] = {};
        swprintf(b, 64, L"Deshacer borrado (%d)", delC);
        SetWindowTextW(hGeBtnUndo, b);
        EnableWindow(hGeBtnUndo, TRUE);
    } else {
        SetWindowTextW(hGeBtnUndo, L"Deshacer borrado");
        EnableWindow(hGeBtnUndo, FALSE);
    }
}
static void RebuildGroupControls(HWND hwnd) {
    DestroyDynamicGroupControls();

    visGroupIndices.clear();
    for (int idx = 0; idx < (int)libraryGroups.size(); ++idx) {
        if (!libraryGroups.at(idx).deleted) visGroupIndices.push_back(idx);
    }
    UpdateGeUndoButton();

    RECT rc;
    GetClientRect(hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int cols = (std::max)(1, (int)visGroupIndices.size());
    int margin = 15, gap = 12;
    int availW = W - 2 * margin - gap * (cols - 1);
    int colW = (std::max)(150, availW / cols);

    HFONT hFont = CreateFontW(17, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    HFONT hSmall = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    int bottomCtrlY = H - 64;

    for (size_t i = 0; i < visGroupIndices.size(); ++i) { int realIdx = visGroupIndices.at(i);
        int x = margin + (int)i * (colW + gap);
        int btnW = 24;
        int editW = (std::max)(40, colW - (btnW * 3 + 6));

        HWND hL = CreateWindowW(L"BUTTON", L"<", WS_VISIBLE | WS_CHILD,
            x, 175, btnW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_LEFTBASE + i), NULL, NULL);
        EnableWindow(hL, i > 0);
        groupLeftBtns.push_back(hL);

        HWND hEd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", libraryGroups.at(realIdx).name.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL | ES_CENTER,
            x + btnW + 2, 175, editW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_EDITBASE + i), NULL, NULL);
        SendMessageW(hEd, WM_SETFONT, (WPARAM)hFont, TRUE);
        groupNameEdits.push_back(hEd);

        HWND hR = CreateWindowW(L"BUTTON", L">", WS_VISIBLE | WS_CHILD,
            x + btnW + 2 + editW + 2, 175, btnW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_RGHTBASE + i), NULL, NULL);
        EnableWindow(hR, i + 1 < libraryGroups.size());
        groupRightBtns.push_back(hR);

        HWND hDel = CreateWindowW(L"BUTTON", L"X", WS_VISIBLE | WS_CHILD,
            x + btnW * 2 + 4 + editW + 2, 175, btnW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_DELBASE + i), NULL, NULL);
        SendMessageW(hDel, WM_SETFONT, (WPARAM)hFont, TRUE);
        groupDelBtns.push_back(hDel);

        // Desplegable de alarmas numeradas (#1, #2...) + botones +Asignar / -Quitar
        HWND hCb = CreateWindowW(L"COMBOBOX", L"",
            WS_VISIBLE | WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL,
            x, bottomCtrlY, colW, 160, hwnd, (HMENU)(UINT_PTR)(ID_GE_COMBOBASE + i), NULL, NULL);
        SendMessageW(hCb, WM_SETFONT, (WPARAM)hSmall, TRUE);
        for (int aIdx = 0; aIdx < (int)alarms.size(); ++aIdx) {
            wchar_t alTxt[128] = {};
            swprintf(alTxt, 128, L"#%d (%02d:%02d) %s", aIdx + 1, alarms.at(aIdx).hour, alarms.at(aIdx).minute, alarms.at(aIdx).message.c_str());
            SendMessageW(hCb, CB_ADDSTRING, 0, (LPARAM)alTxt);
        }
        if (!alarms.empty()) SendMessageW(hCb, CB_SETCURSEL, 0, 0);
        groupAlarmCombos.push_back(hCb);

        int halfW = (colW - 4) / 2;
        HWND hAddA = CreateWindowW(L"BUTTON", L"+ Asignar", WS_VISIBLE | WS_CHILD,
            x, bottomCtrlY + 26, halfW, 26, hwnd, (HMENU)(UINT_PTR)(ID_GE_ASSIGNBASE + i), NULL, NULL);
        SendMessageW(hAddA, WM_SETFONT, (WPARAM)hSmall, TRUE);
        groupAssignBtns.push_back(hAddA);

        HWND hRemA = CreateWindowW(L"BUTTON", L"- Quitar", WS_VISIBLE | WS_CHILD,
            x + halfW + 4, bottomCtrlY + 26, halfW, 26, hwnd, (HMENU)(UINT_PTR)(ID_GE_UNASSGNBASE + i), NULL, NULL);
        SendMessageW(hRemA, WM_SETFONT, (WPARAM)hSmall, TRUE);
        groupUnassignBtns.push_back(hRemA);
    }
}

static std::wstring ImportImageToRelativeFolder(const std::wstring& srcPath) {
    if (srcPath.empty()) return L"";
    // Si ya es relativa ("imagenes\..."), devolverla tal cual
    if (srcPath.find(L':') == std::wstring::npos && srcPath.find(L"\\\\") != 0) {
        return srcPath;
    }

    wchar_t exePath[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    std::wstring exeDir(exePath);
    size_t slash = exeDir.find_last_of(L"\\/");
    exeDir = (slash != std::wstring::npos) ? exeDir.substr(0, slash + 1) : L"";

    std::wstring imgFolder = exeDir + L"imagenes";
    CreateDirectoryW(imgFolder.c_str(), NULL);

    size_t namePos = srcPath.find_last_of(L"\\/");
    std::wstring fileName = (namePos != std::wstring::npos) ? srcPath.substr(namePos + 1) : srcPath;
    std::wstring destFull = imgFolder + L"\\" + fileName;

    // Si existe otro archivo con el mismo nombre y distinto origen, añadir prefijo numérico
    if (_wcsicmp(srcPath.c_str(), destFull.c_str()) != 0) {
        if (GetFileAttributesW(destFull.c_str()) != INVALID_FILE_ATTRIBUTES) {
            wchar_t uniqueName[MAX_PATH] = {};
            swprintf(uniqueName, MAX_PATH, L"%llu_%s", (unsigned long long)GetTickCount64(), fileName.c_str());
            fileName = uniqueName;
            destFull = imgFolder + L"\\" + fileName;
        }
        CopyFileW(srcPath.c_str(), destFull.c_str(), FALSE);
    }

    return L"imagenes\\" + fileName;
}
static void PickMultipleTrayImages(HWND hwnd) {
    OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
    wchar_t filesBuf[8192] = L"";
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Im\u00E1genes (JPG, PNG, BMP)\0*.jpg;*.jpeg;*.png;*.bmp\0Todos\0*.*\0";
    ofn.lpstrFile = filesBuf;
    ofn.nMaxFile = 8192;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;

    if (GetOpenFileNameW(&ofn)) {
        std::wstring dir = filesBuf;
        wchar_t* p = filesBuf + dir.size() + 1;
        if (*p == L'\0') {
            trayPhotos.push_back(ImportImageToRelativeFolder(dir));
        } else {
            while (*p != L'\0') {
                std::wstring fname = p;
                trayPhotos.push_back(ImportImageToRelativeFolder(dir + L"\\" + fname));
                p += fname.size() + 1;
            }
        }
        if (libraryGroups.empty()) {
            libraryGroups.push_back({ L"Medicamento 1", {} });
            RebuildGroupControls(hwnd);
        }
        InvalidateRect(hwnd, NULL, FALSE);
    }
}
static RECT GetTrayItemRect(int idx) {
    int thumbW = 80, thumbH = 80, gap = 10;
    int x = 15 + idx * (thumbW + gap);
    return { x, 70, x + thumbW, 70 + thumbH };
}

static RECT GetGroupCardRect(int gIdx, int totalGroups, int winW, int winH) {
    int margin = 15, gap = 12;
    int cols = (std::max)(1, totalGroups);
    int availW = winW - 2 * margin - gap * (cols - 1);
    int colW = (std::max)(150, availW / cols);
    int x = margin + gIdx * (colW + gap);
    return { x, 208, x + colW, winH - 72 };
}

static std::wstring GetAssignedAlarmNumbersText(const MedGroup& grp) {
    std::wstring res = L"";
    for (int i = 0; i < (int)alarms.size(); ++i) {
        for (const auto& ag : alarms.at(i).medGroups) {
            if (AreGroupsEqual(ag, grp)) {
                if (!res.empty()) res += L", ";
                wchar_t num[16] = {};
                swprintf(num, 16, L"#%d", i + 1);
                res += num;
                break;
            }
        }
    }
    return res.empty() ? L"Sin asignar" : (L"Alarmas: " + res);
}

static LRESULT CALLBACK GroupEditorProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        CreateWindowW(L"BUTTON", L"+ A\u00F1adir Fotos...", WS_VISIBLE | WS_CHILD,
            15, 12, 145, 30, hwnd, (HMENU)ID_GE_ADDFILES, NULL, NULL);

        CreateWindowW(L"BUTTON", L"+ Nueva Medicina", WS_VISIBLE | WS_CHILD,
            170, 12, 145, 30, hwnd, (HMENU)ID_GE_NEWGRP, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Guardar Todo", WS_VISIBLE | WS_CHILD,
            325, 12, 145, 30, hwnd, (HMENU)ID_GE_SAVE, NULL, NULL);

        hGeBtnUndo = CreateWindowW(L"BUTTON", L"Deshacer borrado", WS_VISIBLE | WS_CHILD,
            480, 12, 175, 30, hwnd, (HMENU)ID_GE_UNDO, NULL, NULL);
        UpdateGeUndoButton();

        CreateWindowW(L"STATIC", L"Organiza tus medicinas (arrastra fotos con el rat\u00F3n) y as\u00EDgnalas a cualquier alarma (#1, #2...):",
            WS_VISIBLE | WS_CHILD, 15, 46, 860, 20, hwnd, NULL, NULL, NULL);

        RebuildGroupControls(hwnd);
        break;
    }

    case WM_SIZE:
        SyncNamesFromEdits();
        RebuildGroupControls(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        break;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int totalG = (int)visGroupIndices.size();

        if (id >= ID_GE_LEFTBASE && id < ID_GE_LEFTBASE + totalG) {
            int visIdx = id - ID_GE_LEFTBASE; int gIdx = visGroupIndices.at(visIdx); int prevReal = visGroupIndices.at(visIdx - 1);
            if (gIdx > 0) {
                SyncNamesFromEdits();
                std::swap(libraryGroups.at(gIdx), libraryGroups.at(prevReal));
                RebuildGroupControls(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_RGHTBASE && id < ID_GE_RGHTBASE + totalG) {
            int visIdx = id - ID_GE_RGHTBASE; int gIdx = visGroupIndices.at(visIdx); int nextReal = visGroupIndices.at(visIdx + 1);
            if (gIdx + 1 < totalG) {
                SyncNamesFromEdits();
                std::swap(libraryGroups.at(gIdx), libraryGroups.at(nextReal));
                RebuildGroupControls(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_DELBASE && id < ID_GE_DELBASE + totalG) {
            SyncNamesFromEdits();
            int gIdx = visGroupIndices.at(id - ID_GE_DELBASE);
            MedGroup removed = libraryGroups.at(gIdx);
            libraryGroups.at(gIdx).deleted = true;
            deletedGroupHistory.push_back(gIdx);
            for (auto& al : alarms) {
                al.medGroups.erase(
                    std::remove_if(al.medGroups.begin(), al.medGroups.end(),
                        [&](const MedGroup& x) { return AreGroupsEqual(x, removed); }),
                    al.medGroups.end());
            }
            SaveLibraryGroupsToFile();
            SaveAlarmsToFile();
            RebuildGroupControls(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        }
        if (id == ID_GE_UNDO) {
            int restIdx = -1;
            while (!deletedGroupHistory.empty()) {
                int c = deletedGroupHistory.back();
                deletedGroupHistory.pop_back();
                if (c >= 0 && c < (int)libraryGroups.size() && libraryGroups.at(c).deleted) { restIdx = c; break; }
            }
            if (restIdx == -1) {
                for (int i = (int)libraryGroups.size() - 1; i >= 0; --i) {
                    if (libraryGroups.at(i).deleted) { restIdx = i; break; }
                }
            }
            if (restIdx >= 0) {
                libraryGroups.at(restIdx).deleted = false;
                SaveLibraryGroupsToFile();
                RebuildGroupControls(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_ASSIGNBASE && id < ID_GE_ASSIGNBASE + totalG) {
            SyncNamesFromEdits();
            int visIdx = id - ID_GE_ASSIGNBASE; int gIdx = visGroupIndices.at(visIdx);
            int aSel = (int)SendMessageW(groupAlarmCombos.at(visIdx), CB_GETCURSEL, 0, 0);
            if (aSel >= 0 && aSel < (int)alarms.size()) {
                bool exists = false;
                for (const auto& ag : alarms.at(aSel).medGroups) {
                    if (AreGroupsEqual(ag, libraryGroups.at(gIdx))) { exists = true; break; }
                }
                if (!exists) {
                    alarms.at(aSel).medGroups.push_back(libraryGroups.at(gIdx));
                    if (alarms.at(aSel).type == 0) alarms.at(aSel).type = 2;
                    SaveAlarmsToFile();
                    if (hMgrWnd) SendMessageW(hMgrWnd, WM_USER + 1, 0, 0);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_UNASSGNBASE && id < ID_GE_UNASSGNBASE + totalG) {
            SyncNamesFromEdits();
            int visIdx = id - ID_GE_UNASSGNBASE; int gIdx = visGroupIndices.at(visIdx);
            int aSel = (int)SendMessageW(groupAlarmCombos.at(visIdx), CB_GETCURSEL, 0, 0);
            if (aSel >= 0 && aSel < (int)alarms.size()) {
                auto& vec = alarms.at(aSel).medGroups;
                vec.erase(
                    std::remove_if(vec.begin(), vec.end(),
                        [&](const MedGroup& x) { return AreGroupsEqual(x, libraryGroups.at(gIdx)); }),
                    vec.end());
                SaveAlarmsToFile();
                if (hMgrWnd) SendMessageW(hMgrWnd, WM_USER + 1, 0, 0);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id == ID_GE_ADDFILES) {
            PickMultipleTrayImages(hwnd);
        } else if (id == ID_GE_NEWGRP) {
            SyncNamesFromEdits();
            wchar_t defName[64] = {};
            swprintf(defName, 64, L"Medicamento %d", (int)libraryGroups.size() + 1);
            libraryGroups.push_back({ defName, {} });
            RebuildGroupControls(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (id == ID_GE_SAVE) {
            SyncNamesFromEdits();
            SaveLibraryGroupsToFile();
            SaveAlarmsToFile();
            if (hMgrWnd) SendMessageW(hMgrWnd, WM_USER + 1, 0, 0);
            if (hNotifyTarget) PostMessageW(hNotifyTarget, WM_USER + 2, 0, 0);
            DestroyWindow(hwnd);
            hGeWnd = NULL;
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        int mx = GET_X_LPARAM(lParam);
        int my = GET_Y_LPARAM(lParam);
        POINT pt = { mx, my };

        for (int i = 0; i < (int)trayPhotos.size(); ++i) {
            RECT r = GetTrayItemRect(i);
            if (PtInRect(&r, pt)) {
                isDragging = true;
                dragPhotoPath = trayPhotos.at(i);
                dragFromGroup = -1;
                dragFromPhotoIdx = i;
                dragCursorPos = pt;
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
        }

        RECT rc;
        GetClientRect(hwnd, &rc);
        for (int v = 0; v < (int)visGroupIndices.size(); ++v) { int g = visGroupIndices.at(v);
            RECT card = GetGroupCardRect(v, (int)visGroupIndices.size(), rc.right, rc.bottom);
            if (PtInRect(&card, pt) && !libraryGroups.at(g).photos.empty()) {
                int countP = (int)libraryGroups.at(g).photos.size();
                int slotH = ((int)(card.bottom - card.top - 30)) / countP;
                int pIdx = (std::max)(0, (std::min)(countP - 1, ((int)(my - card.top - 26)) / (std::max)(1, slotH)));
                isDragging = true;
                dragPhotoPath = libraryGroups.at(g).photos.at(pIdx);
                dragFromGroup = g;
                dragFromPhotoIdx = pIdx;
                dragCursorPos = pt;
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
        }
        break;
    }

    case WM_MOUSEMOVE:
        if (isDragging) {
            dragCursorPos.x = GET_X_LPARAM(lParam);
            dragCursorPos.y = GET_Y_LPARAM(lParam);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;

    case WM_LBUTTONUP:
        if (isDragging) {
            ReleaseCapture();
            isDragging = false;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT rc;
            GetClientRect(hwnd, &rc);

            int targetGroup = -2;
            if (pt.y >= 65 && pt.y <= 160) {
                targetGroup = -1;
            } else {
                for (int v = 0; v < (int)visGroupIndices.size(); ++v) { int g = visGroupIndices.at(v);
                    RECT card = GetGroupCardRect(v, (int)visGroupIndices.size(), rc.right, rc.bottom);
                    if (PtInRect(&card, pt)) {
                        targetGroup = g;
                        break;
                    }
                }
            }

            if (targetGroup != -2 && targetGroup != dragFromGroup) {
                MedGroup oldBefore = (dragFromGroup >= 0) ? libraryGroups.at(dragFromGroup) : MedGroup{};

                if (dragFromGroup == -1 && dragFromPhotoIdx >= 0 && dragFromPhotoIdx < (int)trayPhotos.size()) {
                    trayPhotos.erase(trayPhotos.begin() + dragFromPhotoIdx);
                } else if (dragFromGroup >= 0 && dragFromGroup < (int)libraryGroups.size()) {
                    auto& vec = libraryGroups.at(dragFromGroup).photos;
                    if (dragFromPhotoIdx >= 0 && dragFromPhotoIdx < (int)vec.size()) {
                        vec.erase(vec.begin() + dragFromPhotoIdx);
                    }
                    for (auto& al : alarms) {
                        for (auto& ag : al.medGroups) {
                            if (AreGroupsEqual(ag, oldBefore)) ag = libraryGroups.at(dragFromGroup);
                        }
                    }
                }

                if (targetGroup == -1) {
                    trayPhotos.push_back(dragPhotoPath);
                } else if (targetGroup >= 0 && targetGroup < (int)libraryGroups.size()) {
                    MedGroup targetBefore = libraryGroups.at(targetGroup);
                    libraryGroups.at(targetGroup).photos.push_back(dragPhotoPath);
                    for (auto& al : alarms) {
                        for (auto& ag : al.medGroups) {
                            if (AreGroupsEqual(ag, targetBefore)) ag = libraryGroups.at(targetGroup);
                        }
                    }
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int W = rc.right, H = rc.bottom;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, W, H);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

        HBRUSH bg = CreateSolidBrush(RGB(28, 30, 36));
        FillRect(memDC, &rc, bg);
        DeleteObject(bg);

        RECT trayBox = { 12, 66, W - 12, 156 };
        HBRUSH trayBr = CreateSolidBrush(RGB(42, 45, 55));
        FillRect(memDC, &trayBox, trayBr);
        DeleteObject(trayBr);

        Gdiplus::Graphics graphics(memDC);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

        auto resolveImgPath = [&](const std::wstring& relOrAbs) -> std::wstring {
            if (relOrAbs.find(L':') != std::wstring::npos || relOrAbs.find(L"\\\\") == 0) return relOrAbs;
            wchar_t ep[MAX_PATH] = L"";
            GetModuleFileNameW(NULL, ep, MAX_PATH);
            std::wstring d(ep);
            size_t p = d.find_last_of(L"\\/");
            return (p != std::wstring::npos) ? (d.substr(0, p + 1) + relOrAbs) : relOrAbs;
        };

        auto drawThumb = [&](const std::wstring& path, RECT r) {
            std::wstring fullP = resolveImgPath(path);
            Gdiplus::Image img(fullP.c_str());
            if (img.GetLastStatus() == Gdiplus::Ok && img.GetWidth() > 0 && img.GetHeight() > 0) {
                int rw = r.right - r.left, rh = r.bottom - r.top;
                double sc = (std::min)((double)rw / img.GetWidth(), (double)rh / img.GetHeight());
                int dw = (int)(img.GetWidth() * sc), dh = (int)(img.GetHeight() * sc);
                graphics.DrawImage(&img, r.left + (rw - dw) / 2, r.top + (rh - dh) / 2, dw, dh);
            }
        };

        for (int i = 0; i < (int)trayPhotos.size(); ++i) {
            drawThumb(trayPhotos.at(i), GetTrayItemRect(i));
        }

        HPEN cardPen = CreatePen(PS_SOLID, 2, RGB(255, 200, 80));
        HBRUSH cardBr = CreateSolidBrush(RGB(45, 25, 25));
        SelectObject(memDC, cardPen);
        SelectObject(memDC, cardBr);
        SetBkMode(memDC, TRANSPARENT);
        SetTextColor(memDC, RGB(120, 230, 140));

        for (int v = 0; v < (int)visGroupIndices.size(); ++v) { int g = visGroupIndices.at(v);
            RECT card = GetGroupCardRect(v, (int)visGroupIndices.size(), W, H);
            Rectangle(memDC, card.left, card.top, card.right, card.bottom);

            std::wstring badge = GetAssignedAlarmNumbersText(libraryGroups.at(g));
            RECT badgeR = { card.left + 4, card.top + 3, card.right - 4, card.top + 24 };
            DrawTextW(memDC, badge.c_str(), -1, &badgeR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            const auto& photos = libraryGroups.at(g).photos;
            if (!photos.empty()) {
                int countP = (int)photos.size();
                int innerH = (card.bottom - card.top - 30) - 6 * (countP - 1);
                int slotH = (std::max)(20, innerH / countP);
                for (int p = 0; p < countP; ++p) {
                    int y0 = card.top + 26 + p * (slotH + 6);
                    RECT pr = { card.left + 6, y0, card.right - 6, y0 + slotH };
                    drawThumb(photos.at(p), pr);
                }
            }
        }
        DeleteObject(cardPen);
        DeleteObject(cardBr);

        if (isDragging && !dragPhotoPath.empty()) {
            RECT floatR = { dragCursorPos.x - 40, dragCursorPos.y - 40, dragCursorPos.x + 40, dragCursorPos.y + 40 };
            drawThumb(dragPhotoPath, floatR);
        }

        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_CLOSE:
        SyncNamesFromEdits();
        SaveLibraryGroupsToFile();
        SaveAlarmsToFile();
        DestroyWindow(hwnd);
        hGeWnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void RegisterGroupEditorClass(HINSTANCE hInstance) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = GroupEditorProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"GroupEditorWndClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    RegisterClassW(&wc);
}

void OpenGroupEditorWindow(HWND parent, std::vector<MedGroup>* targetGroups, HWND notifyHwnd) {
    (void)parent;
    pOutGroups = targetGroups;
    hNotifyTarget = notifyHwnd;
    trayPhotos.clear();

    if (libraryGroups.empty()) {
        libraryGroups.push_back({ L"Medicamento 1", {} });
    }

    if (!hGeWnd) {
        hGeWnd = CreateWindowExW(0, L"GroupEditorWndClass", L"Biblioteca Visual de Medicinas (Arrastrar y Asignar a Alarmas)",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 920, 620, NULL, NULL, GetModuleHandle(NULL), NULL);
        if (hGeWnd && IsWindow(hGeWnd)) {
            SetWindowPos(hGeWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        ShowWindow(hGeWnd, SW_SHOW);
    } else {
        RebuildGroupControls(hGeWnd);
        SetWindowPos(hGeWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        ShowWindow(hGeWnd, SW_RESTORE);
        SetForegroundWindow(hGeWnd);
        InvalidateRect(hGeWnd, NULL, FALSE);
    }
}
