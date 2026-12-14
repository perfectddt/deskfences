#pragma once

#include <windows.h>
#include <shobjidl.h>

#include <filesystem>
#include <string>
#include <vector>

namespace fence_shell {
void PrepareIconLayer();
void RestoreIconLayer();

// Moves the real desktop icons into the screen rectangle. Returns how many were not on the desktop yet.
// When the rectangle only moves, icons keep the spacing the user arranged.
int PlaceDesktopIcons(const RECT& screen, const std::vector<std::wstring>& paths, RECT& anchor);

std::filesystem::path MakeDesktopShortcut(const std::filesystem::path& target);

HWND DesktopHost();
void DestroyBackdrop(HWND& window);
void MoveBackdrop(HWND& window, const RECT& screen, COLORREF color);

bool OpenFolder(IExplorerBrowser*& browser, HWND parent, const RECT& rect,
    const std::filesystem::path& folder, bool stay, int viewMode, int iconPx, std::wstring& shown);
void CloseFolder(IExplorerBrowser*& browser);
}
