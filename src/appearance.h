#pragma once

#include "layout.h"

namespace appearance {
std::optional<COLORREF> ParseBackground(std::wstring_view text);
COLORREF TextColor(COLORREF background);
inline constexpr ULONGLONG fadeDuration = 180;
std::uint32_t IdleOpacity(std::uint32_t configured);
std::uint32_t FadeOpacity(std::uint32_t from, std::uint32_t to, ULONGLONG elapsed);
bool ApplyOpacity(HWND window, std::uint32_t percent);
std::optional<layout::Appearance> Edit(HINSTANCE instance, HWND owner, const layout::Appearance& current);
std::optional<layout::Appearance> EditItems(HINSTANCE instance, HWND owner, const layout::Appearance& current);
bool RollupHint(HINSTANCE instance, HWND owner);
}
