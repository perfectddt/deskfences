#pragma once

#include <windows.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace desktop {
HWND FindHost();
HWND FindIconList();
// The shell window Show Desktop keeps on screen (the view that owns the icons, or its host).
HWND DesktopSurface();
void PlaceAboveHost(HWND host, std::span<const HWND> windows, bool redraw = true);
bool CoveredByDesktop(HWND host, HWND window);
// True when a sibling icon view is painted above this desktop-hosted window.
bool CoveredOnDesktop(HWND window);
bool HostedOnDesktop(HWND window);
// Show Desktop cloaks and buries top-level windows. A child of the desktop stays with the icons.
void AttachToDesktop(HWND window);
void DetachFromDesktop(HWND window);
bool SinksBelowDesktop(HWND insertAfter);
// Screen coordinates. A desktop child is positioned in its parent's client space.
void MoveOnScreen(HWND window, int x, int y, int width, int height, UINT flags);
void SetToolWindow(HWND window, bool enabled);
void SetHideAllowed(HWND window, bool allowed);
bool HideAllowed(HWND window);

struct SpecialDesktopIcon {
    const wchar_t* name;
    const wchar_t* guid;
};
std::span<const SpecialDesktopIcon> SpecialDesktopIcons();
bool SpecialDesktopIconHidden(const wchar_t* guid);
void SetSpecialDesktopIconHidden(const wchar_t* guid, bool hidden);
bool IconAutoArrange();
void SetIconAutoArrange(bool enabled);
std::optional<bool> LoadIconAutoArrange(const std::filesystem::path& layoutFile);
bool SaveIconAutoArrange(const std::filesystem::path& layoutFile, bool enabled);
// Snap-to-grid pulls parked icons back onto the first column. Hold turns it off and
// remembers the previous value; Release puts that value back.
void HoldIconSnap(const std::filesystem::path& layoutFile);
void ReleaseIconSnap(const std::filesystem::path& layoutFile);
bool IconSnap();
void SetIconSnap(bool enabled);

struct ShellFolder {
    std::wstring name;
    std::filesystem::path path;
};
bool SamePath(const std::filesystem::path& left, const std::filesystem::path& right);
// Profile folders the shell lists on the desktop even though they are not files in the Desktop directory.
std::span<const ShellFolder> ShellFolders();
bool ShellFolderShown(const std::filesystem::path& layoutFile, const std::filesystem::path& folder);
bool SetShellFolderShown(const std::filesystem::path& layoutFile, const std::filesystem::path& folder, bool shown);
bool HiddenShellFolder(const std::filesystem::path& layoutFile, const std::filesystem::path& path);
}
