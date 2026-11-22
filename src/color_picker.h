#pragma once
#include <windows.h>
#include <optional>

namespace colorpicker {
std::optional<COLORREF> Edit(HINSTANCE instance, HWND owner, COLORREF color, const RECT* monitor = nullptr);
}
