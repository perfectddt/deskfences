#include "fence_shell.h"

#include "desktop.h"

#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>

namespace fence_shell {
namespace {
constexpr wchar_t backdropClass[] = L"DeskFences.IconBackdrop";
constexpr wchar_t colorProp[] = L"DeskFencesBackdrop";
bool layerPrepared = false;

LRESULT CALLBACK BackdropProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_ERASEBKGND || message == WM_PAINT) {
        const auto color = static_cast<COLORREF>(reinterpret_cast<ULONG_PTR>(GetPropW(window, colorProp)));
        RECT area{};
        GetClientRect(window, &area);
        PAINTSTRUCT paint{};
        const HDC dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wParam);
        HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &area, brush);
        DeleteObject(brush);
        if (message == WM_PAINT) EndPaint(window, &paint);
        return message == WM_PAINT ? 0 : 1;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void RegisterBackdrop() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSW window{};
    window.lpfnWndProc = BackdropProc;
    window.hInstance = GetModuleHandleW(nullptr);
    window.lpszClassName = backdropClass;
    registered = RegisterClassW(&window) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

std::filesystem::path KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR value = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &value)) && value)
        path = std::filesystem::path(value).lexically_normal();
    CoTaskMemFree(value);
    return path;
}

std::wstring NameOf(IShellFolder& folder, PCUITEMID_CHILD child) {
    STRRET name{};
    if (FAILED(folder.GetDisplayNameOf(child, SHGDN_FORPARSING, &name))) return {};
    std::wstring text;
    if (name.uType == STRRET_WSTR && name.pOleStr) {
        text = name.pOleStr;
        CoTaskMemFree(name.pOleStr);
    } else if (name.uType == STRRET_CSTR) {
        const int count = MultiByteToWideChar(CP_ACP, 0, name.cStr, -1, nullptr, 0);
        text.assign(count > 1 ? count - 1 : 0, L'\0');
        if (count > 1) MultiByteToWideChar(CP_ACP, 0, name.cStr, -1, text.data(), count);
    } else if (name.uType == STRRET_OFFSET && child) {
        text = reinterpret_cast<const wchar_t*>(reinterpret_cast<const BYTE*>(child) + name.uOffset);
    }
    return text;
}

template<typename Apply>
bool WithDesktopView(Apply apply) {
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

struct FoundIcon {
    std::wstring path;
    PITEMID_CHILD pidl = nullptr;
};
}

void PrepareIconLayer() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 500, nullptr);
    const HWND list = desktop::FindIconList();
    if (!list) return;
    SendMessageW(list, LVM_SETBKCOLOR, 0, CLR_NONE);
    SendMessageW(list, LVM_SETTEXTBKCOLOR, 0, CLR_NONE);
    layerPrepared = true;
}

void RestoreIconLayer() {
    if (!layerPrepared) return;
    const HWND list = desktop::FindIconList();
    if (list) {
        SendMessageW(list, LVM_SETBKCOLOR, 0, CLR_DEFAULT);
        SendMessageW(list, LVM_SETTEXTBKCOLOR, 0, CLR_DEFAULT);
    }
    layerPrepared = false;
}

HWND DesktopHost() {
    const HWND list = desktop::FindIconList();
    const HWND view = list ? GetParent(list) : nullptr;
    return view ? GetParent(view) : nullptr;
}

void DestroyBackdrop(HWND& window) {
    if (window && IsWindow(window)) DestroyWindow(window);
    window = nullptr;
}

void MoveBackdrop(HWND& window, const RECT& screen, COLORREF color) {
    const HWND host = DesktopHost();
    if (!host) {
        DestroyBackdrop(window);
        return;
    }
    RegisterBackdrop();
    if (!window || !IsWindow(window) || GetParent(window) != host) {
        DestroyBackdrop(window);
        window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, backdropClass, L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, host, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    if (!window) return;
    SetPropW(window, colorProp, reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(color)));
    POINT origin{screen.left, screen.top};
    ScreenToClient(host, &origin);
    const int width = std::max(0L, screen.right - screen.left);
    const int height = std::max(0L, screen.bottom - screen.top);
    SetWindowPos(window, HWND_BOTTOM, origin.x, origin.y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (const HWND list = desktop::FindIconList()) {
        if (const HWND view = GetParent(list))
            SetWindowPos(view, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    InvalidateRect(window, nullptr, TRUE);
}

int PlaceDesktopIcons(const RECT& screen, const std::vector<std::wstring>& paths, RECT& anchor) {
    if (paths.empty() || screen.right <= screen.left || screen.bottom <= screen.top) return 0;
    PrepareIconLayer();
    const HWND list = desktop::FindIconList();
    if (!list) return static_cast<int>(paths.size());
    int missing = static_cast<int>(paths.size());
    WithDesktopView([&](IFolderView2& folder) {
        folder.SetCurrentFolderFlags(FWF_AUTOARRANGE, 0);
        IShellFolder* shell = nullptr;
        if (FAILED(folder.GetFolder(IID_PPV_ARGS(&shell))) || !shell) return false;
        int count = 0;
        if (FAILED(folder.ItemCount(SVGIO_ALLVIEW, &count)) || count <= 0) {
            shell->Release();
            return false;
        }
        std::vector<FoundIcon> found;
        found.reserve(static_cast<std::size_t>(std::min(count, 4096)));
        for (int index = 0; index < count && index < 4096; ++index) {
            PITEMID_CHILD child = nullptr;
            if (FAILED(folder.Item(index, &child)) || !child) continue;
            auto path = NameOf(*shell, child);
            if (path.empty()) {
                ILFree(child);
                continue;
            }
            found.push_back({std::move(path), child});
        }
        shell->Release();
        const bool sized = anchor.right > anchor.left && anchor.bottom > anchor.top &&
            std::abs((anchor.right - anchor.left) - (screen.right - screen.left)) < 8 &&
            std::abs((anchor.bottom - anchor.top) - (screen.bottom - screen.top)) < 8;
        const int dx = screen.left - anchor.left;
        const int dy = screen.top - anchor.top;
        POINT spacing{75, 90};
        folder.GetDefaultSpacing(&spacing);
        if (spacing.x < 32) spacing.x = 75;
        if (spacing.y < 32) spacing.y = 90;
        const int width = static_cast<int>(screen.right - screen.left);
        const int height = static_cast<int>(screen.bottom - screen.top);
        const int columns = std::max(1, (width - 8) / static_cast<int>(spacing.x));
        const int rows = std::max(1, (static_cast<int>(paths.size()) + columns - 1) / columns);
        int cell = spacing.y;
        if (rows * cell > height - 8) cell = std::max(36, (height - 8) / rows);
        std::vector<PCUITEMID_CHILD> pidls;
        std::vector<POINT> points;
        missing = 0;
        int slot = 0;
        for (const auto& path : paths) {
            const auto icon = std::find_if(found.begin(), found.end(), [&](const FoundIcon& item) {
                return desktop::SamePath(item.path, path);
            });
            if (icon == found.end()) {
                ++missing;
                continue;
            }
            POINT point{};
            if (sized && SUCCEEDED(folder.GetItemPosition(icon->pidl, &point))) {
                point.x += dx;
                point.y += dy;
            } else {
                POINT screenPoint{screen.left + 8 + (slot % columns) * spacing.x,
                    screen.top + 6 + (slot / columns) * cell};
                ScreenToClient(list, &screenPoint);
                point = screenPoint;
            }
            ++slot;
            pidls.push_back(icon->pidl);
            points.push_back(point);
        }
        if (!pidls.empty())
            folder.SelectAndPositionItems(static_cast<UINT>(pidls.size()), pidls.data(), points.data(), SVSI_POSITIONITEM);
        for (const auto& icon : found) ILFree(icon.pidl);
        found.clear();
        anchor = screen;
        return true;
    });
    return missing;
}

std::filesystem::path MakeDesktopShortcut(const std::filesystem::path& target) {
    if (target.empty() || GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    const auto desktop = KnownFolder(FOLDERID_Desktop);
    if (desktop.empty()) return {};
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return {};
    link->SetPath(target.c_str());
    if (!target.parent_path().empty()) link->SetWorkingDirectory(target.parent_path().c_str());
    IPersistFile* file = nullptr;
    std::filesystem::path saved;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
        auto stem = target.filename().wstring();
        if (stem.size() > 4 && CompareStringOrdinal(stem.c_str() + stem.size() - 4, 4, L".lnk", 4, TRUE) == CSTR_EQUAL)
            stem.resize(stem.size() - 4);
        for (auto& character : stem)
            if (std::wstring_view(L"\\/:*?\"<>|").find(character) != std::wstring_view::npos) character = L'_';
        if (stem.empty()) stem = L"引用";
        for (int index = 0; index < 100 && saved.empty(); ++index) {
            auto name = stem;
            if (index) name += L" (" + std::to_wstring(index + 1) + L")";
            auto candidate = desktop / (name + L".lnk");
            if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
            if (SUCCEEDED(file->Save(candidate.c_str(), TRUE))) saved = candidate;
        }
        file->Release();
    }
    link->Release();
    if (!saved.empty()) SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, saved.c_str(), nullptr);
    return saved;
}

void CloseFolder(IExplorerBrowser*& browser) {
    if (!browser) return;
    browser->Destroy();
    browser->Release();
    browser = nullptr;
}

bool OpenFolder(IExplorerBrowser*& browser, HWND parent, const RECT& rect,
    const std::filesystem::path& folder, bool stay, int viewMode, int iconPx, std::wstring& shown) {
    if (!parent || folder.empty() || rect.right <= rect.left || rect.bottom <= rect.top) {
        CloseFolder(browser);
        shown.clear();
        return false;
    }
    const auto mode = static_cast<FOLDERVIEWMODE>(viewMode);
    if (!browser) {
        if (FAILED(CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&browser))))
            return false;
        FOLDERSETTINGS settings{static_cast<UINT>(mode), FWF_AUTOARRANGE | FWF_NOWEBVIEW};
        auto options = static_cast<EXPLORER_BROWSER_OPTIONS>(EBO_NOBORDER | EBO_NOTRAVELLOG);
        if (stay) options = static_cast<EXPLORER_BROWSER_OPTIONS>(options | EBO_NAVIGATEONCE);
        browser->SetOptions(options);
        if (FAILED(browser->Initialize(parent, &rect, &settings))) {
            browser->Release();
            browser = nullptr;
            return false;
        }
        shown.clear();
    } else {
        browser->SetRect(nullptr, rect);
    }
    const auto wanted = folder.lexically_normal().wstring();
    if (shown != wanted) {
        IShellItem* item = nullptr;
        if (FAILED(SHCreateItemFromParsingName(wanted.c_str(), nullptr, IID_PPV_ARGS(&item)))) return false;
        const auto browsed = browser->BrowseToObject(item, SBSP_ABSOLUTE);
        item->Release();
        if (FAILED(browsed)) return false;
        shown = wanted;
    }
    IFolderView2* view = nullptr;
    if (SUCCEEDED(browser->GetCurrentView(IID_PPV_ARGS(&view))) && view) {
        view->SetViewModeAndIconSize(mode, std::clamp(iconPx, 16, 256));
        view->Release();
    }
    return true;
}
}
