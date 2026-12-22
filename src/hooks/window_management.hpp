#pragma once
#include <Windows.h>

void InstallWindowManagement(bool shortcuts, bool taskbar, bool freeCursor);
void UpdateMenuCapture(HWND hwnd, bool visible);
void MapFocusChanged(HWND hwnd, bool active);
