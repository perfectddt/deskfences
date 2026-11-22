#include "desktop.h"

#include <algorithm>

namespace desktop {
namespace {
struct DesktopSearch {
    DWORD explorerPid;
    HWND host = nullptr;
};

BOOL CALLBACK FindDesktopView(HWND window, LPARAM data) {
    auto& search = *reinterpret_cast<DesktopSearch*>(data);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == search.explorerPid && IsWindowVisible(window)) {
        const HWND view = FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr);
        if (view && IsWindowVisible(view)) {
            search.host = window;
            return FALSE;
        }
    }
    return TRUE;
}
}

HWND FindHost() {
    const HWND shell = GetShellWindow();
    DesktopSearch search{};
    if (!shell || !GetWindowThreadProcessId(shell, &search.explorerPid)) {
        return nullptr;
    }
    EnumWindows(FindDesktopView, reinterpret_cast<LPARAM>(&search));
    return search.host ? search.host : (IsWindowVisible(shell) ? shell : nullptr);
}

HWND FindIconList() {
    const auto host = FindHost();
    if (!host) return nullptr;
    const auto view = FindWindowExW(host, nullptr, L"SHELLDLL_DefView", nullptr);
    return view ? FindWindowExW(view, nullptr, L"SysListView32", nullptr) : nullptr;
}

void PlaceAboveHost(HWND host, std::span<const HWND> windows) {
    if (!host || !IsWindow(host)) {
        for (const auto window : windows) {
            if (IsWindowVisible(window)) {
                SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0,
                             SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            }
        }
        return;
    }
    HWND above = HWND_TOP;
    for (HWND candidate = GetWindow(host, GW_HWNDPREV); candidate;
         candidate = GetWindow(candidate, GW_HWNDPREV)) {
        if ((GetWindowLongPtrW(candidate, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) break;
        if (IsWindowVisible(candidate) && !IsIconic(candidate) &&
            std::find(windows.begin(), windows.end(), candidate) == windows.end()) {
            above = candidate;
            break;
        }
    }
    for (const HWND window : windows) {
        if (IsWindowVisible(window) && !IsIconic(window) &&
            SetWindowPos(window, above, 0, 0, 0, 0,
                         SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER)) {
            above = window;
        }
    }
}

void SetToolWindow(HWND window, bool enabled) {
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (((style & WS_EX_TOOLWINDOW) != 0) == enabled) {
        return;
    }
    const bool visible = IsWindowVisible(window);
    if (visible) {
        ShowWindow(window, SW_HIDE);
    }
    SetWindowLongPtrW(window, GWL_EXSTYLE,
                      enabled ? (style | WS_EX_TOOLWINDOW) : (style & ~WS_EX_TOOLWINDOW));
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (visible) {
        ShowWindow(window, SW_SHOWNA);
    }
}
}
