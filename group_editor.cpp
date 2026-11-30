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
static std::vector<MedGroup> editGroups;
static std::vector<HWND> groupNameEdits;
static std::vector<HWND> groupDelBtns;
static std::vector<HWND> groupLeftBtns;
static std::vector<HWND> groupRightBtns;
static std::vector<HWND> groupLeftBtns;
static std::vector<HWND> groupRightBtns;

// Estado de arrastre con el ratón
static bool isDragging = false;
static std::wstring dragPhotoPath;
static int dragFromGroup = -1; // -1 = bandeja, >=0 = índice de grupo
static int dragFromPhotoIdx = -1;
static POINT dragCursorPos = { 0, 0 };

#define ID_GE_ADDFILES 301
#define ID_GE_NEWGRP   302
#define ID_GE_SAVE     303
#define ID_GE_EDITBASE 400
#define ID_GE_DELBASE  500
#define ID_GE_LEFTBASE 600
#define ID_GE_RGHTBASE 700
#define ID_GE_LEFTBASE 600
#define ID_GE_RGHTBASE 700

static void SyncNamesFromEdits() {
    for (size_t i = 0; i < editGroups.size() && i < groupNameEdits.size(); ++i) {
        if (groupNameEdits.at(i)) {
            wchar_t buf[256] = {};
            GetWindowTextW(groupNameEdits.at(i), buf, 256);
            editGroups.at(i).name = buf;
        }
    }
}

static void RebuildGroupNameEdits(HWND hwnd) {
    for (HWND hEd : groupNameEdits) {
        if (hEd) DestroyWindow(hEd);
    }
    groupNameEdits.clear();

    RECT rc;
    GetClientRect(hwnd, &rc);
    int W = rc.right;
    int cols = (std::max)(1, (int)editGroups.size());
    int margin = 15;
    int gap = 12;
    int availW = W - 2 * margin - gap * (cols - 1);
    int colW = (std::max)(120, availW / cols);

    HFONT hFont = CreateFontW(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    for (HWND hBtn : groupDelBtns) if (hBtn) DestroyWindow(hBtn);
    for (HWND hBtn : groupLeftBtns) if (hBtn) DestroyWindow(hBtn);
    for (HWND hBtn : groupRightBtns) if (hBtn) DestroyWindow(hBtn);
    groupDelBtns.clear();
    groupLeftBtns.clear();
    groupRightBtns.clear();

    for (size_t i = 0; i < editGroups.size(); ++i) {
        int x = margin + (int)i * (colW + gap);
        int btnW = 24;
        int editW = (std::max)(40, colW - (btnW * 3 + 6));

        HWND hL = CreateWindowW(L"BUTTON", L"<", WS_VISIBLE | WS_CHILD,
            x, 185, btnW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_LEFTBASE + i), NULL, NULL);
        EnableWindow(hL, i > 0);
        groupLeftBtns.push_back(hL);

        HWND hEd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", editGroups.at(i).name.c_str(),
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL | ES_CENTER,
            x + btnW + 2, 185, editW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_EDITBASE + i), NULL, NULL);
        SendMessageW(hEd, WM_SETFONT, (WPARAM)hFont, TRUE);
        groupNameEdits.push_back(hEd);

        HWND hR = CreateWindowW(L"BUTTON", L">", WS_VISIBLE | WS_CHILD,
            x + btnW + 2 + editW + 2, 185, btnW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_RGHTBASE + i), NULL, NULL);
        EnableWindow(hR, i + 1 < editGroups.size());
        groupRightBtns.push_back(hR);

        HWND hDel = CreateWindowW(L"BUTTON", L"X", WS_VISIBLE | WS_CHILD,
            x + btnW * 2 + 4 + editW + 2, 185, btnW, 28, hwnd, (HMENU)(UINT_PTR)(ID_GE_DELBASE + i), NULL, NULL);
        SendMessageW(hDel, WM_SETFONT, (WPARAM)hFont, TRUE);
        groupDelBtns.push_back(hDel);
    }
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
            trayPhotos.push_back(dir);
        } else {
            while (*p != L'\0') {
                std::wstring fname = p;
                trayPhotos.push_back(dir + L"\\" + fname);
                p += fname.size() + 1;
            }
        }
        if (editGroups.empty()) {
            editGroups.push_back({ L"Toma 1", {} });
            RebuildGroupNameEdits(hwnd);
        }
        InvalidateRect(hwnd, NULL, FALSE);
    }
}
static RECT GetTrayItemRect(int idx) {
    int thumbW = 84, thumbH = 84, gap = 10;
    int x = 15 + idx * (thumbW + gap);
    return { x, 72, x + thumbW, 72 + thumbH };
}

static RECT GetGroupCardRect(int gIdx, int totalGroups, int winW, int winH) {
    int margin = 15, gap = 12;
    int cols = (std::max)(1, totalGroups);
    int availW = winW - 2 * margin - gap * (cols - 1);
    int colW = (std::max)(120, availW / cols);
    int x = margin + gIdx * (colW + gap);
    return { x, 218, x + colW, winH - 55 };
}

static LRESULT CALLBACK GroupEditorProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        CreateWindowW(L"BUTTON", L"+ A\u00F1adir Fotos...", WS_VISIBLE | WS_CHILD,
            15, 12, 145, 30, hwnd, (HMENU)ID_GE_ADDFILES, NULL, NULL);

        CreateWindowW(L"BUTTON", L"+ Nuevo Grupo", WS_VISIBLE | WS_CHILD,
            170, 12, 135, 30, hwnd, (HMENU)ID_GE_NEWGRP, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Guardar Grupos", WS_VISIBLE | WS_CHILD,
            315, 12, 145, 30, hwnd, (HMENU)ID_GE_SAVE, NULL, NULL);

        CreateWindowW(L"STATIC", L"1) A\u00F1ade fotos   2) Arrastra cada foto con el rat\u00F3n dentro de su grupo   3) Pon nombre arriba de cada columna:",
            WS_VISIBLE | WS_CHILD, 15, 48, 780, 20, hwnd, NULL, NULL, NULL);

        RebuildGroupNameEdits(hwnd);
        break;
    }

    case WM_SIZE:
        SyncNamesFromEdits();
        RebuildGroupNameEdits(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        break;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id >= ID_GE_LEFTBASE && id < ID_GE_LEFTBASE + (int)editGroups.size()) {
            int gIdx = id - ID_GE_LEFTBASE;
            if (gIdx > 0) {
                SyncNamesFromEdits();
                std::swap(editGroups.at(gIdx), editGroups.at(gIdx - 1));
                RebuildGroupNameEdits(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_RGHTBASE && id < ID_GE_RGHTBASE + (int)editGroups.size()) {
            int gIdx = id - ID_GE_RGHTBASE;
            if (gIdx + 1 < (int)editGroups.size()) {
                SyncNamesFromEdits();
                std::swap(editGroups.at(gIdx), editGroups.at(gIdx + 1));
                RebuildGroupNameEdits(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_LEFTBASE && id < ID_GE_LEFTBASE + (int)editGroups.size()) {
            int gIdx = id - ID_GE_LEFTBASE;
            if (gIdx > 0) {
                SyncNamesFromEdits();
                std::swap(editGroups.at(gIdx), editGroups.at(gIdx - 1));
                RebuildGroupNameEdits(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_RGHTBASE && id < ID_GE_RGHTBASE + (int)editGroups.size()) {
            int gIdx = id - ID_GE_RGHTBASE;
            if (gIdx + 1 < (int)editGroups.size()) {
                SyncNamesFromEdits();
                std::swap(editGroups.at(gIdx), editGroups.at(gIdx + 1));
                RebuildGroupNameEdits(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        if (id >= ID_GE_DELBASE && id < ID_GE_DELBASE + (int)editGroups.size()) {
            SyncNamesFromEdits();
            int gIdx = id - ID_GE_DELBASE;
            editGroups.erase(editGroups.begin() + gIdx);
            if (editGroups.empty()) {
                editGroups.push_back({ L"Medicamento 1", {} });
            }
            RebuildGroupNameEdits(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        }
        if (id == ID_GE_ADDFILES) {
            PickMultipleTrayImages(hwnd);
        } else if (id == ID_GE_NEWGRP) {
            SyncNamesFromEdits();
            wchar_t defName[64] = {};
            swprintf(defName, 64, L"Medicamento %d", (int)editGroups.size() + 1);
            editGroups.push_back({ defName, {} });
            RebuildGroupNameEdits(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (id == ID_GE_SAVE) {
            SyncNamesFromEdits();
            if (pOutGroups) {
                pOutGroups->clear();
                for (const auto& g : editGroups) {
                    if (!g.photos.empty() || !g.name.empty()) {
                        pOutGroups->push_back(g);
                    }
                }
            }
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
        for (int g = 0; g < (int)editGroups.size(); ++g) {
            RECT card = GetGroupCardRect(g, (int)editGroups.size(), rc.right, rc.bottom);
            if (PtInRect(&card, pt) && !editGroups.at(g).photos.empty()) {
                int countP = (int)editGroups.at(g).photos.size();
                int slotH = (card.bottom - card.top - 10) / countP;
                int pIdx = (std::max)(0, (std::min)(countP - 1, ((int)(my - card.top - 5)) / (std::max)(1, slotH)));
                isDragging = true;
                dragPhotoPath = editGroups.at(g).photos.at(pIdx);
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
            if (pt.y >= 65 && pt.y <= 165) {
                targetGroup = -1;
            } else {
                for (int g = 0; g < (int)editGroups.size(); ++g) {
                    RECT card = GetGroupCardRect(g, (int)editGroups.size(), rc.right, rc.bottom);
                    if (PtInRect(&card, pt)) {
                        targetGroup = g;
                        break;
                    }
                }
            }

            if (targetGroup != -2 && targetGroup != dragFromGroup) {
                if (dragFromGroup == -1 && dragFromPhotoIdx >= 0 && dragFromPhotoIdx < (int)trayPhotos.size()) {
                    trayPhotos.erase(trayPhotos.begin() + dragFromPhotoIdx);
                } else if (dragFromGroup >= 0 && dragFromGroup < (int)editGroups.size()) {
                    auto& vec = editGroups.at(dragFromGroup).photos;
                    if (dragFromPhotoIdx >= 0 && dragFromPhotoIdx < (int)vec.size()) {
                        vec.erase(vec.begin() + dragFromPhotoIdx);
                    }
                }
                if (targetGroup == -1) {
                    trayPhotos.push_back(dragPhotoPath);
                } else if (targetGroup >= 0 && targetGroup < (int)editGroups.size()) {
                    editGroups.at(targetGroup).photos.push_back(dragPhotoPath);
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

        RECT trayBox = { 12, 68, W - 12, 162 };
        HBRUSH trayBr = CreateSolidBrush(RGB(42, 45, 55));
        FillRect(memDC, &trayBox, trayBr);
        DeleteObject(trayBr);

        Gdiplus::Graphics graphics(memDC);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

        auto drawThumb = [&](const std::wstring& path, RECT r) {
            Gdiplus::Image img(path.c_str());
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

        for (int g = 0; g < (int)editGroups.size(); ++g) {
            RECT card = GetGroupCardRect(g, (int)editGroups.size(), W, H);
            Rectangle(memDC, card.left, card.top, card.right, card.bottom);

            const auto& photos = editGroups.at(g).photos;
            if (!photos.empty()) {
                int countP = (int)photos.size();
                int innerH = (card.bottom - card.top - 12) - 6 * (countP - 1);
                int slotH = innerH / countP;
                for (int p = 0; p < countP; ++p) {
                    int y0 = card.top + 6 + p * (slotH + 6);
                    RECT pr = { card.left + 6, y0, card.right - 6, y0 + slotH };
                    drawThumb(photos.at(p), pr);
                }
            }
        }
        DeleteObject(cardPen);
        DeleteObject(cardBr);

        if (isDragging && !dragPhotoPath.empty()) {
            RECT floatR = { dragCursorPos.x - 42, dragCursorPos.y - 42, dragCursorPos.x + 42, dragCursorPos.y + 42 };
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
    RegisterClassW(&wc);
}

void OpenGroupEditorWindow(HWND parent, std::vector<MedGroup>* targetGroups, HWND notifyHwnd) {
    pOutGroups = targetGroups;
    hNotifyTarget = notifyHwnd;
    trayPhotos.clear();
    editGroups = targetGroups ? *targetGroups : std::vector<MedGroup>();
    if (editGroups.empty()) {
        editGroups.push_back({ L"Medicamento 1", {} });
    }

    if (!hGeWnd) {
        hGeWnd = CreateWindowExW(0, L"GroupEditorWndClass", L"Organizador Visual de Cajas y Pastillas (Arrastrar con rat\u00F3n)",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 820, 560, parent, NULL, GetModuleHandle(NULL), NULL);
        ShowWindow(hGeWnd, SW_SHOW);
    } else {
        RebuildGroupNameEdits(hGeWnd);
        ShowWindow(hGeWnd, SW_RESTORE);
        SetForegroundWindow(hGeWnd);
        InvalidateRect(hGeWnd, NULL, FALSE);
    }
}