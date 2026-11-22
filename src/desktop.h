#pragma once

#include <windows.h>

#include <span>

namespace desktop {
HWND FindHost();
HWND FindIconList();
void PlaceAboveHost(HWND host, std::span<const HWND> windows);
void SetToolWindow(HWND window, bool enabled);
}
