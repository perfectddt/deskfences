#include "desktop.h"

#include <exdisp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <algorithm>
#include <shobjidl.h>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace desktop {
bool IsShellDesktop(HWND window) {
    wchar_t name[32]{};
    return window && GetClassNameW(window, name, 32) &&
        (!lstrcmpW(name, L"WorkerW") || !lstrcmpW(name, L"Progman") ||
         !lstrcmpW(name, L"SHELLDLL_DefView"));
}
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

HWND DesktopSurface() {
    const HWND host = FindHost();
    if (!host) return nullptr;
    // Parent to the view itself so a later WorkerW split carries the fence with the icons.
    const HWND view = FindWindowExW(host, nullptr, L"SHELLDLL_DefView", nullptr);
    return view ? view : host;
}

void PlaceAboveHost(HWND host, std::span<const HWND> windows, bool redraw) {
    const UINT flags = SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER |
        (redraw ? 0 : SWP_NOREDRAW);
    HWND parent = nullptr;
    for (const HWND window : windows) {
        if (IsWindow(window) && GetParent(window)) {
            parent = GetParent(window);
            break;
        }
    }
    if (parent) {
        // Siblings of the icon view: stay above the icons and below any other desktop child.
        HWND after = HWND_TOP;
        for (const HWND window : windows) {
            if (!IsWindowVisible(window) || IsIconic(window) || GetParent(window) != parent) continue;
            if (SetWindowPos(window, after, 0, 0, 0, 0, flags)) after = window;
        }
        return;
    }
    if (!host || !IsWindow(host)) {
        for (const auto window : windows) {
            if (IsWindowVisible(window)) {
                SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0, flags);
            }
        }
        return;
    }
    HWND above = HWND_TOP;
    for (HWND candidate = GetWindow(host, GW_HWNDPREV); candidate;
         candidate = GetWindow(candidate, GW_HWNDPREV)) {
        if ((GetWindowLongPtrW(candidate, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) break;
        if (!IsWindowVisible(candidate) || IsIconic(candidate)) continue;
        if (std::find(windows.begin(), windows.end(), candidate) != windows.end()) continue;
        // The wallpaper WorkerW sits above the icon host and would cover a fence,
        // while the icons themselves stay visible. Stay under real windows instead.
        if (IsShellDesktop(candidate)) continue;
        above = candidate;
        break;
    }
    for (const HWND window : windows) {
        if (IsWindowVisible(window) && !IsIconic(window) &&
            SetWindowPos(window, above, 0, 0, 0, 0, flags)) {
            above = window;
        }
    }
}

constexpr wchar_t hideAllowedProp[] = L"DeskFencesHideAllowed";

void SetHideAllowed(HWND window, bool allowed) {
    if (!window) return;
    if (allowed) SetPropW(window, hideAllowedProp, reinterpret_cast<HANDLE>(1));
    else RemovePropW(window, hideAllowedProp);
}

bool HideAllowed(HWND window) {
    return window && GetPropW(window, hideAllowedProp) != nullptr;
}

bool CoveredByDesktop(HWND host, HWND window) {
    if (!IsWindow(window) || !IsWindowVisible(window) || IsIconic(window)) return false;
    bool seen = false;
    const HWND start = host && IsWindow(host) ? host : window;
    for (HWND candidate = GetWindow(start, GW_HWNDPREV); candidate;
         candidate = GetWindow(candidate, GW_HWNDPREV)) {
        if (candidate == window) {
            seen = true;
            continue;
        }
        if ((GetWindowLongPtrW(candidate, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) break;
        if (!seen || !IsWindowVisible(candidate) || IsIconic(candidate)) continue;
        if (IsShellDesktop(candidate)) return true;
    }
    return host && IsWindow(host) && !seen;
}

bool HostedOnDesktop(HWND window) {
    return IsWindow(window) && IsShellDesktop(GetParent(window));
}

bool CoveredOnDesktop(HWND window) {
    const HWND parent = GetParent(window);
    if (!IsShellDesktop(parent)) return false;
    for (HWND sibling = GetWindow(window, GW_HWNDPREV); sibling;
         sibling = GetWindow(sibling, GW_HWNDPREV)) {
        if (GetParent(sibling) != parent) continue;
        wchar_t name[32]{};
        if (!GetClassNameW(sibling, name, 32)) continue;
        if (!lstrcmpW(name, L"SysListView32") || !lstrcmpW(name, L"SHELLDLL_DefView")) return true;
    }
    return false;
}

void AttachToDesktop(HWND window) {
    const HWND surface = DesktopSurface();
    if (!surface || !IsWindow(window) || GetParent(window) == surface) return;
    RECT screen{};
    if (!GetWindowRect(window, &screen)) return;
    const bool iconic = IsIconic(window);
    if (iconic) {
        const auto style = GetWindowLongPtrW(window, GWL_STYLE);
        if (style & WS_MINIMIZE) SetWindowLongPtrW(window, GWL_STYLE, style & ~WS_MINIMIZE);
    }
    // Reparenting a visible window can hide it; allow that one transition.
    SetHideAllowed(window, true);
    SetParent(window, surface);
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & WS_CHILD) == 0)
        SetWindowLongPtrW(window, GWL_STYLE, (style | WS_CHILD) & ~static_cast<LONG_PTR>(WS_POPUP));
    SetHideAllowed(window, false);
    POINT origin{screen.left, screen.top};
    ScreenToClient(surface, &origin);
    const UINT flags = SWP_NOACTIVATE | SWP_NOZORDER | (iconic ? SWP_SHOWWINDOW : 0);
    SetWindowPos(window, nullptr, origin.x, origin.y,
        std::max(1L, screen.right - screen.left), std::max(1L, screen.bottom - screen.top), flags);
}

void DetachFromDesktop(HWND window) {
    if (!IsWindow(window) || !GetParent(window)) return;
    RECT screen{};
    if (!GetWindowRect(window, &screen)) return;
    SetHideAllowed(window, true);
    SetParent(window, nullptr);
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (style & WS_CHILD)
        SetWindowLongPtrW(window, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_CHILD)) | WS_POPUP);
    SetHideAllowed(window, false);
    SetWindowPos(window, HWND_TOP, screen.left, screen.top,
        std::max(1L, screen.right - screen.left), std::max(1L, screen.bottom - screen.top),
        SWP_NOACTIVATE);
}

bool SinksBelowDesktop(HWND insertAfter) {
    return insertAfter == HWND_BOTTOM || insertAfter == HWND_NOTOPMOST || IsShellDesktop(insertAfter);
}

void MoveOnScreen(HWND window, int x, int y, int width, int height, UINT flags) {
    POINT origin{x, y};
    if (const HWND parent = GetParent(window)) ScreenToClient(parent, &origin);
    SetWindowPos(window, nullptr, origin.x, origin.y, width, height, flags | SWP_NOZORDER);
}

void SetToolWindow(HWND window, bool enabled) {
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (((style & WS_EX_TOOLWINDOW) != 0) == enabled) {
        return;
    }
    const bool visible = IsWindowVisible(window);
    if (visible) {
        SetHideAllowed(window, true);
        ShowWindow(window, SW_HIDE);
        SetHideAllowed(window, false);
    }
    SetWindowLongPtrW(window, GWL_EXSTYLE,
                      enabled ? (style | WS_EX_TOOLWINDOW) : (style & ~WS_EX_TOOLWINDOW));
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (visible) {
        ShowWindow(window, SW_SHOWNA);
    }
}

std::span<const SpecialDesktopIcon> SpecialDesktopIcons() {
    static constexpr SpecialDesktopIcon icons[]{
        {L"此电脑", L"{20D04FE0-3AEA-1069-A2D8-08002B30309D}"},
        {L"回收站", L"{645FF040-5081-101B-9F08-00AA002F954E}"},
        {L"网络", L"{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}"},
        {L"控制面板", L"{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}"},
        {L"用户的文件", L"{59031a47-3f72-44a7-89c5-5595fe6b30ee}"},
    };
    return icons;
}

bool SpecialDesktopIconHidden(const wchar_t* guid) {
    if (!guid) return false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel",
            0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
    DWORD value = 0, size = sizeof(value);
    const auto status = RegQueryValueExW(key, guid, nullptr, nullptr,
        reinterpret_cast<BYTE*>(&value), &size);
    RegCloseKey(key);
    return status == ERROR_SUCCESS && value != 0;
}

void SetSpecialDesktopIconHidden(const wchar_t* guid, bool hidden) {
    if (!guid) return;
    constexpr const wchar_t* keys[]{
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\ClassicStartMenu",
    };
    const DWORD value = hidden ? 1 : 0;
    for (const auto* path : keys) {
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) continue;
        RegSetValueExW(key, guid, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
        RegCloseKey(key);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

template<typename Apply>
bool WithDesktopFolder(Apply apply) {
    IShellWindows* windows = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows)))) return false;
    VARIANT location;
    VariantInit(&location);
    location.vt = VT_I4;
    location.lVal = CSIDL_DESKTOP;
    VARIANT empty;
    VariantInit(&empty);
    IDispatch* dispatch = nullptr;
    long handle = 0;
    const auto found = windows->FindWindowSW(&location, &empty, SWC_DESKTOP, &handle, SWFO_NEEDDISPATCH, &dispatch);
    windows->Release();
    if (FAILED(found) || !dispatch) return false;
    IServiceProvider* provider = nullptr;
    auto result = dispatch->QueryInterface(IID_PPV_ARGS(&provider));
    dispatch->Release();
    if (FAILED(result)) return false;
    IShellBrowser* browser = nullptr;
    result = provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser));
    provider->Release();
    if (FAILED(result)) return false;
    IShellView* view = nullptr;
    result = browser->QueryActiveShellView(&view);
    browser->Release();
    if (FAILED(result)) return false;
    IFolderView2* folder = nullptr;
    result = view->QueryInterface(IID_PPV_ARGS(&folder));
    view->Release();
    if (FAILED(result)) return false;
    const bool applied = apply(*folder);
    folder->Release();
    return applied;
}

bool IconAutoArrange() {
    bool arranged = true;
    WithDesktopFolder([&arranged](IFolderView2& folder) {
        DWORD flags = 0;
        if (FAILED(folder.GetCurrentFolderFlags(&flags))) return false;
        arranged = (flags & FWF_AUTOARRANGE) != 0;
        return true;
    });
    return arranged;
}

void SetIconAutoArrange(bool enabled) {
    WithDesktopFolder([enabled](IFolderView2& folder) {
        const DWORD flags = enabled ? static_cast<DWORD>(FWF_AUTOARRANGE) : 0;
        return SUCCEEDED(folder.SetCurrentFolderFlags(FWF_AUTOARRANGE, flags));
    });
}

std::filesystem::path IconArrangeFile(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-desktop.txt");
}

std::optional<bool> LoadIconAutoArrange(const std::filesystem::path& layoutFile) {
    std::ifstream input(IconArrangeFile(layoutFile));
    std::string line;
    while (std::getline(input, line)) {
        if (line == "autoArrange=1") return true;
        if (line == "autoArrange=0") return false;
    }
    return std::nullopt;
}

bool WriteIconArrange(const std::filesystem::path& layoutFile, std::string_view body) {
    if (layoutFile.empty()) return false;
    std::ofstream output(IconArrangeFile(layoutFile), std::ios::binary | std::ios::trunc);
    output << body;
    return static_cast<bool>(output);
}

bool SaveIconAutoArrange(const std::filesystem::path& layoutFile, bool enabled) {
    if (layoutFile.empty()) return false;
    std::string kept;
    {
        std::ifstream input(IconArrangeFile(layoutFile));
        std::string line;
        while (std::getline(input, line))
            if (line.rfind("autoArrange=", 0) != 0 && !line.empty()) kept += line + "\n";
    }
    kept += enabled ? "autoArrange=1\n" : "autoArrange=0\n";
    return WriteIconArrange(layoutFile, kept);
}

void SetIconSnap(bool enabled) {
    WithDesktopFolder([enabled](IFolderView2& folder) {
        const DWORD flags = enabled ? static_cast<DWORD>(FWF_SNAPTOGRID) : 0;
        return SUCCEEDED(folder.SetCurrentFolderFlags(FWF_SNAPTOGRID, flags));
    });
}

POINT IconGridSpacing() {
    // GetSpacing is the cell Explorer uses for 对齐图标到网格. GetDefaultSpacing is the small-icon
    // glyph (about 96 by 18 on this desktop). Snapping to that, or to the 90 it was replaced
    // with, is exactly a half row: icons already sit on that finer step.
    POINT spacing{};
    WithDesktopFolder([&](IFolderView2& folder) {
        POINT read{};
        if (SUCCEEDED(folder.GetSpacing(&read)) && read.x >= 32 && read.y >= 32) spacing = read;
        return true;
    });
    if (spacing.y < 32) {
        if (const HWND list = FindIconList()) {
            const LRESULT regular = SendMessageW(list, LVM_GETITEMSPACING, FALSE, 0);
            const POINT read{static_cast<LONG>(LOWORD(regular)), static_cast<LONG>(HIWORD(regular))};
            if (read.x >= 32 && read.y >= 32) spacing = read;
        }
    }
    if (spacing.x < 32) spacing.x = std::max(GetSystemMetrics(SM_CXICONSPACING), 75);
    if (spacing.y < 32) spacing.y = std::max(GetSystemMetrics(SM_CYICONSPACING), 75);
    return spacing;
}

int IconImageSize() {
    int size = 0;
    WithDesktopFolder([&](IFolderView2& folder) {
        FOLDERVIEWMODE mode = FVM_AUTO;
        int read = 0;
        if (SUCCEEDED(folder.GetViewModeAndIconSize(&mode, &read)) && read > 0) size = read;
        return true;
    });
    return size;
}

bool ShowDesktopContextMenu(std::vector<std::wstring>& paths, POINT point) {
    if (paths.empty()) return false;
    // WM_CONTEXTMENU carries the point in 16-bit halves. A coordinate that does not fit is left
    // to the classic menu instead of opening one at the wrong place.
    if (point.x < -32768 || point.x > 32767 || point.y < -32768 || point.y > 32767) return false;
    const HWND list = FindIconList();
    if (!list) return false;
    // Each path is parsed on its own rather than looked up in the view's item list: an icon on
    // a page that is not showing is still a desktop item, and one the view can select. A path
    // that is not on the desktop does not parse against the desktop folder, and falls through
    // to the classic menu.
    struct Held {
        std::vector<PIDLIST_ABSOLUTE> items;
        ~Held() {
            for (const auto item : items) CoTaskMemFree(item);
        }
    } held;
    std::vector<PCUITEMID_CHILD> selected;
    for (const auto& path : paths) {
        PIDLIST_ABSOLUTE id = nullptr;
        if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr)) || !id) return false;
        held.items.push_back(id);
        selected.push_back(ILFindLastID(id));
    }
    bool ready = false;
    WithDesktopFolder([&](IFolderView2& folder) {
        IShellView* view = nullptr;
        if (FAILED(folder.QueryInterface(IID_PPV_ARGS(&view))) || !view) return false;
        const auto flags = static_cast<SVSIF>(SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_FOCUSED);
        HRESULT picked = view->SelectItem(selected.front(), flags);
        for (std::size_t index = 1; index < selected.size() && SUCCEEDED(picked); ++index)
            picked = view->SelectItem(selected[index], SVSI_SELECT);
        view->Release();
        if (FAILED(picked)) return false;
        ready = true;
        return true;
    });
    if (!ready) return false;
    // The desktop's own window builds the menu Windows 11 shows; an IContextMenu queried from
    // this process only gets the classic one. The view shows the menu of what it has selected,
    // wherever the icons themselves are, and puts it at `point`. An icon a fence has hidden is
    // not in the view's list: selecting it changes nothing, and the menu is the desktop's own.
    // The call returns once that menu closes. Nothing else is done to the input state first:
    // with this thread's input attached to Explorer's, or the desktop forced to the foreground,
    // the view treats the message as synthetic and shows no menu at all.
    MSG pending{};
    while (PeekMessageW(&pending, nullptr, WM_RBUTTONUP, WM_RBUTTONUP, PM_REMOVE)) {}
    while (PeekMessageW(&pending, nullptr, WM_CANCELMODE, WM_CANCELMODE, PM_REMOVE)) {}
    const LPARAM packed = MAKELPARAM(static_cast<WORD>(point.x), static_cast<WORD>(point.y));
    SendMessageW(list, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(list), packed);
    return true;
}

void SnapIconsToGrid() {
    const HWND list = FindIconList();
    if (!list) return;
    // Arranging across processes does nothing on the Windows 11 desktop. Toggling the flag is
    // what makes Explorer move the icons it already has onto its own rows and columns.
    SetIconSnap(false);
    SetIconSnap(true);
}

bool IconSnap() {
    bool snapped = false;
    WithDesktopFolder([&snapped](IFolderView2& folder) {
        DWORD flags = 0;
        if (FAILED(folder.GetCurrentFolderFlags(&flags))) return false;
        snapped = (flags & FWF_SNAPTOGRID) != 0;
        return true;
    });
    return snapped;
}

void HoldIconSnap(const std::filesystem::path& layoutFile) {
    if (layoutFile.empty()) return;
    const auto file = IconArrangeFile(layoutFile);
    std::string kept;
    std::optional<bool> existing;
    {
        std::ifstream input(file);
        std::string line;
        while (std::getline(input, line)) {
            if (line == "snapHeld=1") existing = true;
            else if (line == "snapHeld=0") existing = false;
            else if (!line.empty()) kept += line + "\n";
        }
    }
    // A second hold must not record the value it already turned off.
    if (!existing) existing = IconSnap();
    kept += *existing ? "snapHeld=1\n" : "snapHeld=0\n";
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output << kept;
    SetIconSnap(false);
}

void NoteHeldIconSnap(const std::filesystem::path& layoutFile, bool enabled) {
    if (layoutFile.empty()) return;
    const auto file = IconArrangeFile(layoutFile);
    std::string kept;
    bool present = false;
    {
        std::ifstream input(file);
        std::string line;
        while (std::getline(input, line)) {
            if (line == "snapHeld=1" || line == "snapHeld=0") present = true;
            else if (!line.empty()) kept += line + "\n";
        }
    }
    if (!present) return;
    kept += enabled ? "snapHeld=1\n" : "snapHeld=0\n";
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output << kept;
}

void ReleaseIconSnap(const std::filesystem::path& layoutFile) {
    if (layoutFile.empty()) return;
    const auto file = IconArrangeFile(layoutFile);
    std::string kept;
    std::optional<bool> held;
    {
        std::ifstream input(file);
        std::string line;
        while (std::getline(input, line)) {
            if (line == "snapHeld=1") held = true;
            else if (line == "snapHeld=0") held = false;
            else if (!line.empty()) kept += line + "\n";
        }
    }
    if (!held) return;
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output << kept;
    SetIconSnap(*held);
}

bool SamePath(const std::filesystem::path& left, const std::filesystem::path& right) {
    const auto first = left.lexically_normal().native();
    const auto second = right.lexically_normal().native();
    return CompareStringOrdinal(first.c_str(), -1, second.c_str(), -1, TRUE) == CSTR_EQUAL;
}

namespace {
std::wstring Widen(const std::string& text) {
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(count > 0 ? count : 0, L'\0');
    if (count > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), count);
    return out;
}

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(count > 1 ? count - 1 : 0, '\0');
    if (count > 1) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), count, nullptr, nullptr);
    return out;
}

std::filesystem::path KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR value = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &value)) && value)
        path = std::filesystem::path(value).lexically_normal();
    CoTaskMemFree(value);
    return path;
}

bool OnDesktopDirectory(const std::filesystem::path& item) {
    if (!item.is_absolute()) return false;
    const auto parent = item.lexically_normal().parent_path();
    const auto desktop = KnownFolder(FOLDERID_Desktop);
    const auto shared = KnownFolder(FOLDERID_PublicDesktop);
    const auto matches = [&](const std::filesystem::path& folder) {
        return !folder.empty() && SamePath(parent, folder);
    };
    return matches(desktop) || matches(shared);
}

std::filesystem::path ShellFolderFile(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-shell-folders.txt");
}

std::vector<std::filesystem::path> ShownShellFolders(const std::filesystem::path& layoutFile) {
    std::vector<std::filesystem::path> shown;
    std::ifstream input(ShellFolderFile(layoutFile), std::ios::binary);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        constexpr std::string_view prefix = "show=";
        if (!line.starts_with(prefix)) continue;
        auto path = std::filesystem::path(Widen(line.substr(prefix.size()))).lexically_normal();
        if (!path.empty()) shown.push_back(std::move(path));
    }
    return shown;
}

std::vector<ShellFolder> CollectShellFolders() {
    std::vector<ShellFolder> folders;
    const auto profile = KnownFolder(FOLDERID_Profile);
    IShellFolder* raw = nullptr;
    if (FAILED(SHGetDesktopFolder(&raw)) || !raw) return folders;
    IEnumIDList* enumerator = nullptr;
    const auto listed = raw->EnumObjects(nullptr,
        SHCONTF_FOLDERS | SHCONTF_INCLUDEHIDDEN, &enumerator);
    if (FAILED(listed) || !enumerator) {
        raw->Release();
        return folders;
    }
    while (folders.size() < 40) {
        PITEMID_CHILD child = nullptr;
        if (enumerator->Next(1, &child, nullptr) != S_OK || !child) break;
        PWSTR value = nullptr;
        std::wstring reference;
        if (SUCCEEDED(SHGetNameFromIDList(child, SIGDN_FILESYSPATH, &value)) && value)
            reference = value;
        CoTaskMemFree(value);
        value = nullptr;
        auto path = std::filesystem::path(reference).lexically_normal();
        const auto attributes = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
        const bool directory = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
        if (directory && !OnDesktopDirectory(path) && (profile.empty() || !SamePath(path, profile))) {
            const bool exists = std::any_of(folders.begin(), folders.end(),
                [&](const ShellFolder& folder) { return SamePath(folder.path, path); });
            if (!exists) {
                std::wstring name;
                if (SUCCEEDED(SHGetNameFromIDList(child, SIGDN_NORMALDISPLAY, &value)) && value)
                    name = value;
                CoTaskMemFree(value);
                if (name.empty()) name = path.filename().wstring();
                folders.push_back({std::move(name), std::move(path)});
            } else {
                CoTaskMemFree(child);
                continue;
            }
        }
        CoTaskMemFree(child);
    }
    enumerator->Release();
    raw->Release();
    std::sort(folders.begin(), folders.end(), [](const ShellFolder& left, const ShellFolder& right) {
        return CompareStringOrdinal(left.name.c_str(), -1, right.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    return folders;
}
}

std::span<const ShellFolder> ShellFolders() {
    static const auto folders = CollectShellFolders();
    return folders;
}

bool ShellFolderShown(const std::filesystem::path& layoutFile, const std::filesystem::path& folder) {
    if (layoutFile.empty()) return false;
    const auto shown = ShownShellFolders(layoutFile);
    return std::any_of(shown.begin(), shown.end(),
        [&](const std::filesystem::path& path) { return SamePath(path, folder); });
}

bool SetShellFolderShown(const std::filesystem::path& layoutFile, const std::filesystem::path& folder, bool shown) {
    if (layoutFile.empty() || folder.empty()) return false;
    auto paths = ShownShellFolders(layoutFile);
    const auto existing = std::find_if(paths.begin(), paths.end(),
        [&](const std::filesystem::path& path) { return SamePath(path, folder); });
    if (shown && existing == paths.end()) paths.push_back(folder.lexically_normal());
    else if (!shown && existing != paths.end()) paths.erase(existing);
    std::ofstream output(ShellFolderFile(layoutFile), std::ios::binary | std::ios::trunc);
    for (const auto& path : paths) output << "show=" << Narrow(path.native()) << "\n";
    return static_cast<bool>(output);
}

bool HiddenShellFolder(const std::filesystem::path& layoutFile, const std::filesystem::path& path) {
    if (path.empty()) return false;
    for (const auto& folder : ShellFolders()) {
        if (SamePath(folder.path, path)) return !ShellFolderShown(layoutFile, folder.path);
    }
    return false;
}
}
