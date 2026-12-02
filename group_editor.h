#pragma once
#include <windows.h>
#include <vector>
#include "alarm_manager.h"

void RegisterGroupEditorClass(HINSTANCE hInstance);
void OpenGroupEditorWindow(HWND parent, std::vector<MedGroup>* targetGroups, HWND notifyHwnd);
