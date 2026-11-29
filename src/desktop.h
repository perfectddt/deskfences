#pragma once

#include <windows.h>

#include <span>

namespace desktop {
HWND FindHost();
HWND FindIconList();
void PlaceAboveHost(HWND host, std::span<const HWND> windows, bool redraw = true);
void SetToolWindow(HWND window, bool enabled);
}
