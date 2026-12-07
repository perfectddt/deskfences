#include "desktop.h"

#include <exdisp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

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

void PlaceAboveHost(HWND host, std::span<const HWND> windows, bool redraw) {
    const UINT flags = SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER |
        (redraw ? 0 : SWP_NOREDRAW);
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
        wchar_t name[32]{};
        if (GetClassNameW(candidate, name, 32) &&
            (!lstrcmpW(name, L"WorkerW") || !lstrcmpW(name, L"Progman"))) continue;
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
        wchar_t name[32]{};
        if (GetClassNameW(candidate, name, 32) &&
            (!lstrcmpW(name, L"WorkerW") || !lstrcmpW(name, L"Progman"))) return true;
    }
    return host && IsWindow(host) && !seen;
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

bool SaveIconAutoArrange(const std::filesystem::path& layoutFile, bool enabled) {
    if (layoutFile.empty()) return false;
    std::ofstream output(IconArrangeFile(layoutFile), std::ios::binary | std::ios::trunc);
    output << (enabled ? "autoArrange=1\n" : "autoArrange=0\n");
    return static_cast<bool>(output);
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
