#pragma once

#include <windows.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace desktop {
HWND FindHost();
HWND FindIconList();
void PlaceAboveHost(HWND host, std::span<const HWND> windows, bool redraw = true);
bool CoveredByDesktop(HWND host, HWND window);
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
