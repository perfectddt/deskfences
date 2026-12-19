#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <commctrl.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shobjidl.h>

#include "app_icon_ids.h"
#include "appearance.h"
#include "appearance_templates.h"
#include "layout.h"
#include "desktop.h"
#include "desktop_monitor.h"
#include "desktop_placement.h"
#include "desktop_picker.h"
#include "fence_icons.h"
#include "peek_shortcut.h"
#include "plugins.h"
#include "org_tasks.h"
#include "portal.h"
#include "portal_drop.h"
#include "snapshots.h"
#include "wallpaper.h"
#include "settings.h"
#include "shell_menu.h"
#include "text_match.h"
#include "plugin_store.h"
#include "todo_plugin_api.h"
#include "desktop_pages.h"
#include "icon_pages.h"
#include "fence_files.h"
#include "fence_shell.h"
#include "organizer.h"
#include "item_selection.h"
#include "menu_style.h"
#include "dialog_style.h"
#include "ui_theme.h"
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <set>
#include <utility>

namespace {
constexpr int listId = 100;
constexpr int peekId = 101;
constexpr int removeId = 102;
constexpr int exitId = 103;
constexpr int createId = 104;
constexpr int deleteId = 105;
constexpr int portalId = 106;
constexpr int upId = 107;
constexpr int refreshId = 108;
constexpr int backId = 109;
constexpr int forwardId = 110;
constexpr int rollupId = 111;
constexpr int visibilityId = 112;
constexpr int desktopModeId = 113;
constexpr int desktopImportId = 114;
constexpr int detachTabId = 116;
constexpr int moveTabLeftId = 117;
constexpr int moveTabRightId = 118;
constexpr int previousPageHotkey = 120;
constexpr int nextPageHotkey = 121;
constexpr int snapshotsId = 122;
constexpr int appearanceId = 123;
constexpr int pluginsId = 124;
constexpr int peekSettingsId = 127;
constexpr int moreId = 128;
constexpr int closeFenceId = 129;
constexpr int addId = 130;
constexpr int addFilesId = 131;
constexpr int addReferencesId = 132;
constexpr int templatesId = 133;
constexpr int renameFenceId = 134;
constexpr int lockFenceId = 135;
constexpr int pinId = 137;
constexpr int dataFolderId = 138;
constexpr int organizeTrayId = 139;
constexpr int todoCreateId = 140;
constexpr int snapId = 141;
constexpr int autoArrangeId = 142;
constexpr int firstSpecialIconId = 1700;
constexpr int firstShellFolderId = 1800;
constexpr int firstSortId = 430;
constexpr int reverseSortId = 438;
constexpr int firstViewId = 450;
constexpr int showItemsId = 456;
constexpr int detailsViewId = 457;
constexpr int tilesViewId = 458;
constexpr int contentViewId = 459;
constexpr int detailsPaneId = 490;
constexpr int previewPaneId = 491;
constexpr int extensionsId = 492;
constexpr int compactId = 493;
constexpr int settingsId = 605;
constexpr int openFilesId = 606;
constexpr int aboutId = 607;
constexpr wchar_t appVersion[] = L"2.8";
constexpr UINT firstMoveDisplayId = 3200;
constexpr std::array gridSizes{0u, 24u, 40u, 64u, 96u};
constexpr int firstTabDestinationId = 2000;
constexpr int firstViewPageId = 2100;
constexpr int firstMovePageId = 2200;
constexpr int firstMirrorPageId = 2300;
constexpr UINT trayDisplayBase = 4000;
constexpr UINT trayDisplayStride = layout::pageCount + 1;
constexpr UINT_PTR portalTimer = 1;
constexpr UINT_PTR changeTimer = 2;
constexpr UINT folderChanged = WM_APP + 1;
constexpr UINT trayEvent = WM_APP + 2;
constexpr UINT desktopSync = WM_APP + 3;
constexpr UINT desktopFilesChanged = WM_APP + 4;
constexpr UINT selectFenceTab = WM_APP + 5;
constexpr UINT reconcilePages = WM_APP + 6;
constexpr UINT iconReady = WM_APP + 7;
constexpr UINT fadeRecheck = WM_APP + 8;
constexpr UINT pointerRecheck = WM_APP + 9;
constexpr UINT backdropReady = WM_APP + 10;
constexpr UINT switchDesktopPage = WM_APP + 11;
constexpr UINT arrangeDesktopIcons = WM_APP + 13;
constexpr UINT iconDragNotice = WM_APP + 19;
constexpr UINT showItemMenu = WM_APP + 21;
constexpr UINT managedFilesChanged = WM_APP + 12;
constexpr UINT_PTR managedFilesTimer = 9;
constexpr UINT_PTR desktopIconsTimer = 10;
constexpr UINT_PTR fadeDelayTimer = 7;
constexpr UINT_PTR fadeFrameTimer = 8;
constexpr UINT_PTR rollupFrameTimer = 12;
constexpr UINT_PTR headerShadeTimer = 13;
constexpr UINT_PTR rollupPointerTimer = 14;
constexpr UINT_PTR ruleDebounceTimer = 3;
constexpr UINT_PTR ruleReadTimer = 4;
constexpr UINT_PTR topologyTimer = 5;
constexpr UINT_PTR trayRetryTimer = 6;
constexpr UINT_PTR snapshotDailyTimer = 15;
constexpr UINT_PTR snapshotChangeTimer = 16;
constexpr UINT_PTR showDesktopTimer = 17;
constexpr UINT_PTR iconPlaceTimer = 18;
constexpr UINT_PTR iconDragSettleTimer = 21;
constexpr UINT_PTR iconParkTimer = 22;
// How often icons are looked for under a fence. A new file, a desktop refresh, or Explorer
// arranging the icons itself can put one there between the moves DeskFences makes itself.
constexpr UINT_PTR iconFenceTimer = 23;
constexpr UINT iconFencePoll = 1500;
// How often the parked icons are looked at. A desktop refresh brings them back, and
// they should not stay for long.
constexpr UINT iconParkPoll = 500;
constexpr int iconDragArm = 1;
constexpr int iconDragNext = 2;
constexpr int iconDragPrev = 3;
constexpr int iconDragDrop = 4;
constexpr UINT trayIconId = 1;
constexpr wchar_t fenceClass[] = L"DeskFences.Prototype";
constexpr wchar_t trayClass[] = L"DeskFences.Tray";

enum class Navigation { Visit, Back, Forward, Refresh, Resume };

struct Application;

struct FadeState {
    HWND tracked = nullptr;
    bool nonClient = false;
    bool waiting = false;
    bool animating = false;
    std::uint32_t current = layout::maximumOpacity;
    std::uint32_t from = layout::maximumOpacity;
    std::uint32_t target = layout::maximumOpacity;
    ULONGLONG start = 0;
};

struct Fence {
    Application& app;
    HWND window = nullptr;
    HWND list = nullptr;
    HWND iconBackdrop = nullptr;
    IExplorerBrowser* folderBrowser = nullptr;
    std::wstring shownFolder;
    RECT iconAnchor{};
    bool useDesktopIcons = false;
    HWND more = nullptr;
    HWND addButton = nullptr;
    HWND hotHeaderButton = nullptr;
    HWND pressedHeaderButton = nullptr;
    HMENU actions = nullptr;
    HMENU addMenu = nullptr;
    menus::Theme menuTheme;
    HMENU sortMenu = nullptr;
    HMENU viewMenu = nullptr;
    HMENU showMenu = nullptr;
    HMENU displayMenu = nullptr;
    std::vector<HMONITOR> displayTargets;
    int firstGridRow = 0;
    int gridDragOffset = -1;
    // An item being moved to a new place inside the fence: the row it comes from and the row it
    // is over. `reorderOver < 0` means nothing is being moved.
    int reorderFrom = -1;
    int reorderOver = -1;
    RECT sidePane{};
    RECT detailsHeader{};
    std::wstring panePath;
    std::wstring paneInfo;
    std::wstring panePreview;
    std::optional<wallpaper::Image> paneImage;
    struct ItemInfo { std::wstring type, size, modified; };
    std::map<std::wstring, ItemInfo> itemInfo;
    std::size_t nextReference = 0;
    std::map<std::wstring, std::uint32_t> opened;
    RECT preferredBounds{};
    std::wstring title;
    layout::FenceType type = layout::FenceType::Files;
    HMODULE todoPluginModule = nullptr;
    const DeskFencesTodoPlugin* todoPlugin = nullptr;
    HWND todoPluginView = nullptr;
    std::filesystem::path portalRoot;
    std::filesystem::path managedFolder;
    std::set<std::wstring> desktopItems;
    // Right-click menus are shown after the button-up has finished. Opening one from the
    // click itself makes Windows 11 cancel it before it is drawn.
    std::vector<std::wstring> menuPaths;
    POINT menuPoint{};
    bool menuExtended = false;
    bool menuRefresh = false;
    std::vector<std::wstring> shelvedItems;
    bool fileDropRegistered = false;
    bool headerDropRegistered = false;
    std::wstring dragHint;
    portal::Listing listing;
    std::shared_ptr<portal::Job> job;
    std::unique_ptr<portal::Subscription> watcher;
    std::unique_ptr<portal::Subscription> managedWatch;
    std::shared_ptr<std::filesystem::path> dropFolder;
    std::vector<std::filesystem::path> history;
    std::size_t historyIndex = 0;
    Navigation pendingNavigation = Navigation::Visit;
    LRESULT resumeScroll = 0;
    bool directoryDirty = false;
    std::wstring status;
    bool saveFailed = false;
    bool rolledUp = false;
    bool hovered = false;
    bool hoverExpanded = false;
    bool rollupAnimating = false;
    bool quietResize = false;
    int rollupHeight = 0;
    int rollupFrom = 0;
    int rollupTarget = 0;
    ULONGLONG rollupStart = 0;
    int rollupPaintTop = 0;
    bool headerShadeAnimating = false;
    int headerShade = 0;
    int headerShadeFrom = 0;
    int headerShadeTarget = 0;
    ULONGLONG headerShadeStart = 0;
    bool rollupHintShown = false;
    bool showingRollupHint = false;
    SIZE shapeSize{};
    int shapeRadius = -1;
    layout::Corners shapeCorners = layout::Corners::Square;
    HWND tabs = nullptr;
    HMENU tabActions = nullptr;
    HMENU tabDestinations = nullptr;
    std::uint32_t tabGroup = 0;
    bool activeTab = false;
    std::uint32_t tabOrder = 0;
    std::uint32_t desktopPage = 0;
    HMENU pageMenu = nullptr;
    HMENU movePageMenu = nullptr;
    HMENU mirrorPageMenu = nullptr;
    std::vector<std::uint32_t> mirroredPages;
    std::vector<layout::DisplayPlacement> placements;
    layout::Appearance appearance;
    HBRUSH backgroundBrush = nullptr;
    HFONT headingFont = nullptr;
    HFONT bodyFont = nullptr;
    HFONT referenceFont = nullptr;
    HFONT managedFont = nullptr;
    HFONT desktopFont = nullptr;
    bool titleHovered = false;
    COLORREF bodyColor = RGB(37, 44, 57);
    COLORREF headerColor = RGB(37, 44, 57);
    COLORREF headerHoverColor = RGB(24, 28, 38);
    COLORREF headerText = RGB(247, 249, 252);
    COLORREF backgroundText = 0;
    HMONITOR frostMonitor = nullptr;
    std::shared_ptr<wallpaper::Backdrop> frost;
    wallpaper::Image frosted;
    wallpaper::Image frostedHeader;
    bool useWallpaper = false;
    FadeState fade;
    bool menuOpen = false;
    bool ownMenu = false;
    bool sizingFrame = false;
    bool holdingDesktop = false;
    bool closing = false;
    RECT moveOrigin{};
    POINT moveGrab{};
    bool moveSnappedX = false;
    bool moveSnappedY = false;
    bool movingTitle = false;
    // Nonzero while a desktop-hosted fence is dragging itself. The system move
    // loop activates the window, which raises the icon view and cancels the move.
    WPARAM desktopSizeHit = 0;
    HWND mergeTarget = nullptr;
    std::wstring mergeHint;
};

bool TodoFence(const Fence& fence) {
    return fence.type == layout::FenceType::Todo;
}

struct DesktopVisibility;

struct CarriedIcon {
    std::wstring id;
    POINT origin{};
};

struct Application {
    HINSTANCE instance = nullptr;
    std::filesystem::path layoutFile;
    std::vector<std::unique_ptr<Fence>> fences;
    unsigned nextNumber = 1;
    bool peeking = false;
    peek::Binding peekShortcut;
    bool peekSettingsOpen = false;
    HWND previousForeground = nullptr;
    WPARAM nextWatchToken = 1;
    HWND tray = nullptr;
    UINT taskbarCreated = 0;
    bool trayReady = false;
    bool modernTray = false;
    bool fencesHidden = false;
    bool desktopMode = true;
    bool pinned = false;
    bool snap = true;
    menus::Theme trayTheme;
    HWND desktopHost = nullptr;
    HWND desktopIconList = nullptr;
    LRESULT desktopIconCount = -1;
    std::set<std::wstring> suppressedDesktopItems;
    HWINEVENTHOOK foregroundHook = nullptr;
    HWINEVENTHOOK minimizeHook = nullptr;
    HWINEVENTHOOK cloakHook = nullptr;
    HWINEVENTHOOK showHook = nullptr;
    IAppVisibility* appVisibility = nullptr;
    DWORD appVisibilityCookie = 0;
    DesktopVisibility* visibilitySink = nullptr;
    ULONGLONG showDesktopUntil = 0;
    bool desktopPickerOpen = false;
    bool pluginsOpen = false;
    desktop::Registrations ruleWatches{};
    desktop::DesktopBaseline ruleBaseline;
    std::shared_ptr<desktop::Catalog> ruleRead;
    bool ruleDirty = false;
    bool ruleUnavailable = false;
    desktop::Topology topology;
    std::map<std::uint64_t, std::uint32_t> displayPages;
    bool previousPageRegistered = false;
    bool nextPageRegistered = false;
    pages::Options pageOptions;
    pages::Editor* pageEditor = nullptr;
    std::vector<iconpages::Assignment> iconPages;
    bool iconPagesSeeded = false;
    HHOOK pageMouseHook = nullptr;
    HHOOK pageKeyboardHook = nullptr;
    POINT pageDragStart{};
    bool pageChordActive = false;
    bool pageLeftHeld = false;
    bool pageRightHeld = false;
    bool pageChordUsed = false;
    // Set when a button-down was eaten by the page chord. Only that button's up
    // may be eaten too. The other down already reached Windows; eating its up
    // leaves the button logically held until Ctrl+Alt+Del resets input.
    bool pageSwallowLeftUp = false;
    bool pageSwallowRightUp = false;
    HMONITOR pageDragMonitor = nullptr;
    bool pageIconDrag = false;
    bool pageEdgeLatched = false;
    bool pageIconCarried = false;
    bool pageIconDropPending = false;
    POINT pageIconDragStart{};
    // Where the button was let go, as the hook saw it. The cursor can be gone by the time
    // the drop is handled.
    POINT pageIconDropAt{};
    std::vector<CarriedIcon> pageCarried;
    // Icons picked on the page that was just left. Parking them drops the shell's selection,
    // and “把选中的图标移到这里” still means them.
    std::vector<iconpages::LiveIcon> pageSelection;
    std::vector<iconpages::Move> pageIconSettle;
    int pageIconSettleLeft = 0;
    // Every icon where it was when a drag started. A drop that lands on one of these sends the
    // dragged icon back, and an icon the shell shoved off its spot is put back here.
    std::vector<iconpages::LiveIcon> pageIconAtPress;
    // Icons the last arrange found on a page that is not showing.
    std::vector<std::wstring> pageIconsParked;
    // Every icon on the desktop as the last arrange read it, and when that was.
    int pageIconTotal = 0;
    ULONGLONG pageIconArrangedAt = 0;
    ULONGLONG pageIconShortSince = 0;
    int pageIconRepairs = 0;
    bool iconSnapHeld = false;
    bool snapshotsOpen = false;
    bool appearanceOpen = false;
    bool settingsOpen = false;
    bool movingFiles = false;
    HWND fileDragSource = nullptr;
    bool organizerEnabled = false;
    bool organizeAllPending = false;
    bool autoArrange = true;
    bool autoArrangeKnown = false;
    bool snapshotDaily = false;
    bool snapshotOnChange = false;
    bool savingSnapshot = false;
    std::vector<organizer::Plan> organizingPlans;
    std::optional<layout::State> pendingRestore;
    HWND pendingDissolve = nullptr;
    icons::Cache iconCache;
    std::map<HMONITOR, std::shared_ptr<wallpaper::Backdrop>> backdrops;
};

void WatchShowDesktop(Application& app) {
    if (!app.tray || !app.desktopMode || (app.fencesHidden && !app.peeking)) return;
    app.showDesktopUntil = GetTickCount64() + 8000;
    SetTimer(app.tray, showDesktopTimer, 200, nullptr);
}

struct DesktopVisibility final : IAppVisibilityEvents {
    explicit DesktopVisibility(Application& owner) : owner(owner) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, IID_IAppVisibilityEvents)) {
            *object = static_cast<IAppVisibilityEvents*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --refs;
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE AppVisibilityOnMonitorChanged(
        HMONITOR, MONITOR_APP_VISIBILITY, MONITOR_APP_VISIBILITY current) override {
        if (current == MAV_NO_APP_VISIBLE) WatchShowDesktop(owner);
        if (owner.tray) PostMessageW(owner.tray, desktopSync, 0, 0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE LauncherVisibilityChange(WINBOOL) override { return S_OK; }
    Application& owner;
    ULONG refs = 1;
};

void StartDesktopVisibility(Application& app) {
    if (app.appVisibility) return;
    if (FAILED(CoCreateInstance(CLSID_AppVisibility, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&app.appVisibility)))) return;
    app.visibilitySink = new (std::nothrow) DesktopVisibility(app);
    if (!app.visibilitySink ||
        FAILED(app.appVisibility->Advise(app.visibilitySink, &app.appVisibilityCookie))) {
        if (app.visibilitySink) {
            app.visibilitySink->Release();
            app.visibilitySink = nullptr;
        }
        app.appVisibility->Release();
        app.appVisibility = nullptr;
        app.appVisibilityCookie = 0;
    }
}

void StopDesktopVisibility(Application& app) {
    if (app.appVisibility && app.appVisibilityCookie) {
        app.appVisibility->Unadvise(app.appVisibilityCookie);
        app.appVisibilityCookie = 0;
    }
    if (app.appVisibility) {
        app.appVisibility->Release();
        app.appVisibility = nullptr;
    }
    if (app.visibilitySink) {
        auto* sink = app.visibilitySink;
        app.visibilitySink = nullptr;
        sink->Release();
    }
}

HWND desktopSignalWindow = nullptr;

bool IsSelectedFence(const Fence& fence) {
    return fence.tabGroup == 0 || fence.activeTab;
}

HMONITOR FenceMonitor(const Fence& fence) {
    return MonitorFromRect(&fence.preferredBounds, MONITOR_DEFAULTTONEAREST);
}

HMONITOR CursorMonitor() {
    POINT point{};
    return GetCursorPos(&point) ? MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST)
                               : MonitorFromPoint({}, MONITOR_DEFAULTTOPRIMARY);
}

std::wstring DisplayKey(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (monitor && GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&info))) {
        return info.szDevice;
    }
    return {};
}

std::uint64_t DisplayIdentity(const Application& app, HMONITOR monitor) {
    const auto display = std::find_if(app.topology.displays.begin(), app.topology.displays.end(),
        [monitor](const auto& item) { return item.handle == monitor; });
    return display == app.topology.displays.end() ? 0 : display->identity;
}
void RememberActivePages(const Application& app);

std::uint32_t ActivePage(const Application& app, HMONITOR monitor) {
    const auto found = app.displayPages.find(DisplayIdentity(app, monitor));
    return found == app.displayPages.end() ? 0 : found->second;
}

unsigned PageCount(const Application& app, HMONITOR monitor) {
    const auto found = app.pageOptions.counts.find(DisplayIdentity(app,monitor));
    return found == app.pageOptions.counts.end() ? 4 : found->second;
}

void SetActivePage(Application& app, HMONITOR monitor, std::uint32_t page) {
    app.displayPages[DisplayIdentity(app, monitor)] = page;
    RememberActivePages(app);
}

bool IsOnCurrentPage(const Fence& fence) {
    if (!fence.app.pageOptions.enabled) return true;
    const auto page = ActivePage(fence.app, FenceMonitor(fence));
    return fence.desktopPage == page ||
        std::find(fence.mirroredPages.begin(), fence.mirroredPages.end(), page) != fence.mirroredPages.end();
}

void RememberActivePages(const Application& app) {
    if (app.layoutFile.empty()) return;
    pages::Options saved = pages::Load(app.layoutFile);
    for (const auto& [display, page] : app.displayPages) {
        if (!display || page >= layout::pageCount) continue;
        const auto count = saved.counts.find(display);
        saved.active[display] = count == saved.counts.end() ? page : std::min(page, count->second - 1);
    }
    pages::Save(app.layoutFile, saved);
}

void RestoreActivePages(Application& app) {
    const auto saved = pages::Load(app.layoutFile);
    for (const auto& display : app.topology.displays) {
        const auto found = saved.active.find(display.identity);
        if (found == saved.active.end()) continue;
        const unsigned count = PageCount(app, display.handle);
        if (count) app.displayPages[display.identity] = std::min(found->second, count - 1);
    }
}

bool CanSwitchPage(const Application& app) {
    return app.pageOptions.enabled && (app.trayReady || app.previousPageRegistered || app.nextPageRegistered);
}

void RecordFencePlacement(Fence& fence) {
    if (const auto placement = desktop::RecordPlacement(fence.app.topology,
            {fence.preferredBounds, fence.desktopPage})) {
        desktop::RememberPlacement(fence.placements, *placement);
    }
}

void SharePlacement(Fence& source, bool record) {
    if (record) RecordFencePlacement(source);
    if (source.tabGroup) {
        for (const auto& member : source.app.fences) {
            if (member->tabGroup == source.tabGroup) {
                member->preferredBounds = source.preferredBounds;
                member->desktopPage = source.desktopPage;
                member->mirroredPages = source.mirroredPages;
                if (record && member.get() != &source) member->placements = source.placements;
            }
        }
    }
}

void CALLBACK ForegroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (!desktopSignalWindow) return;
    // Moving a fence runs inside the settings dialog loop. Posting work back onto
    // that same queue waits behind the move and the window stops following the cursor.
    if (auto* app = reinterpret_cast<Application*>(GetWindowLongPtrW(desktopSignalWindow, GWLP_USERDATA));
        app && std::any_of(app->fences.begin(), app->fences.end(),
            [](const auto& fence) { return fence->sizingFrame; })) return;
    PostMessageW(desktopSignalWindow, desktopSync, 0, 0);
}

void CALLBACK DesktopKept(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG, DWORD, DWORD) {
    if (!desktopSignalWindow || !window || object != OBJID_WINDOW) return;
    auto* app = reinterpret_cast<Application*>(GetWindowLongPtrW(desktopSignalWindow, GWLP_USERDATA));
    wchar_t name[64]{};
    if (GetClassNameW(window, name, 64) && lstrcmpW(name, fenceClass) == 0) {
        if (app) WatchShowDesktop(*app);
        PostMessageW(desktopSignalWindow, desktopSync, 0, 0);
        return;
    }
    // Show Desktop hides windows without minimizing or cloaking them. The desktop view
    // staying visible is the reliable signal that the fences should still be showing.
    if (!app || !app->desktopMode || event != EVENT_OBJECT_SHOW) return;
    if (!lstrcmpW(name, L"SHELLDLL_DefView") || !lstrcmpW(name, L"Progman") || !lstrcmpW(name, L"WorkerW"))
        WatchShowDesktop(*app);
}

bool KeepFenceVisible(const Fence& fence) {
    return fence.app.desktopMode && (!fence.app.fencesHidden || fence.app.peeking) &&
        IsSelectedFence(fence) && IsOnCurrentPage(fence);
}

bool FenceIsCloaked(HWND window) {
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0;
}

void PositionFence(Fence& fence, RECT bounds, bool redraw);
void UpdateFade(Fence& fence, bool immediate = false, bool hover = false);
void PreviewMerge(Fence& fence, const Fence* target);
Fence* MergeTargetAtCursor(Fence& source);
void GroupWith(Fence& source, Fence& destination);
void SharePlacement(Fence& source, bool record = true);
void UpdateBackdrop(Fence& fence, bool refresh = false);
bool SaveChanges(Fence& fence);

void ShowFenceAtDesktopDepth(Fence& fence);

void PlaceFenceIcons(Fence& fence);

void RefreshFenceFolder(Fence& fence);

void ClearIconsFromFences(Application& app);

bool UsesDesktopIcons(const Fence& fence) {
    return fence.useDesktopIcons && fence.portalRoot.empty() && fence.managedFolder.empty() && !TodoFence(fence);
}

bool FenceNeedsReveal(const Fence& fence) {
    if (IsIconic(fence.window) || !IsWindowVisible(fence.window) || FenceIsCloaked(fence.window))
        return true;
    if (desktop::HostedOnDesktop(fence.window))
        return desktop::CoveredOnDesktop(fence.window) || GetParent(fence.window) != desktop::DesktopSurface();
    return desktop::CoveredByDesktop(fence.app.desktopHost, fence.window);
}

void SyncDesktop(Application& app, bool rediscover = false) {
    if (app.desktopMode) {
        if (const HWND host = desktop::FindHost()) app.desktopHost = host;
        else if (rediscover) app.desktopHost = nullptr;
        // Show Desktop removes top-level windows. The icon view stays, so live there.
        for (const auto& fence : app.fences) {
            if (KeepFenceVisible(*fence)) desktop::AttachToDesktop(fence->window);
            else desktop::DetachFromDesktop(fence->window);
            appearance::ApplyOpacity(fence->window, fence->fade.current);
        }
    } else {
        for (const auto& fence : app.fences) {
            desktop::DetachFromDesktop(fence->window);
            appearance::ApplyOpacity(fence->window, fence->fade.current);
        }
    }
    const bool active = app.desktopMode;
    std::array<HWND, layout::maxFences> windows{};
    std::size_t count = 0;
    const BOOL excludeFromPeek = active ? TRUE : FALSE;
    for (const auto& fence : app.fences) {
        desktop::SetToolWindow(fence->window, active);
        DwmSetWindowAttribute(fence->window, DWMWA_EXCLUDED_FROM_PEEK, &excludeFromPeek, sizeof(excludeFromPeek));
        windows[count++] = fence->window;
        if (!fence->sizingFrame && !fence->rollupAnimating && !fence->hoverExpanded &&
            KeepFenceVisible(*fence) && FenceNeedsReveal(*fence)) {
            ShowFenceAtDesktopDepth(*fence);
        }
    }
    // Reordering while a move loop is active redraws the window and makes it flash.
    // A modal settings dialog dispatches that loop, so stop before any further window work.
    if (std::any_of(app.fences.begin(), app.fences.end(),
            [](const auto& fence) {
                return fence->sizingFrame || fence->rollupAnimating || fence->hoverExpanded;
            })) return;
    if (active && !app.peeking && !app.fencesHidden && app.autoArrangeKnown) {
        desktop::SetIconAutoArrange(app.autoArrange);
    }
    if (active && !app.peeking && !app.fencesHidden) {
        POINT cursor{};
        const HWND hit = GetCursorPos(&cursor) ? WindowFromPoint(cursor) : nullptr;
        const HWND hover = hit ? GetAncestor(hit, GA_ROOT) : nullptr;
        const bool hovering = hover &&
            std::find(windows.begin(), windows.begin() + count, hover) != windows.begin() + count;
        if (app.pinned && !desktop::HostedOnDesktop(windows[0])) {
            HWND above = HWND_TOPMOST;
            if (hovering) {
                SetWindowPos(hover, HWND_TOPMOST, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
                above = hover;
            }
            for (const auto window : std::span(windows).first(count)) {
                if (window == hover) continue;
                SetWindowPos(window, above, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
                above = window;
            }
        } else if (hovering) {
            // Keep the fence under the pointer above every other fence, then stack the rest.
            std::array<HWND, layout::maxFences> ordered{};
            ordered[0] = hover;
            std::size_t orderedCount = 1;
            for (const auto window : std::span(windows).first(count))
                if (window != hover) ordered[orderedCount++] = window;
            desktop::PlaceAboveHost(app.desktopHost, std::span(ordered).first(orderedCount));
        } else {
            desktop::PlaceAboveHost(app.desktopHost, std::span(windows).first(count));
        }
    }
}

void ShowFenceAtDesktopDepth(Fence& fence) {
    if (fence.holdingDesktop) return;
    fence.holdingDesktop = true;
    if (IsIconic(fence.window)) {
        const auto style = GetWindowLongPtrW(fence.window, GWL_STYLE);
        if (style & WS_MINIMIZE) SetWindowLongPtrW(fence.window, GWL_STYLE, style & ~WS_MINIMIZE);
        RECT now{};
        const bool parked = !GetWindowRect(fence.window, &now) || now.left <= -32000 || now.top <= -32000;
        if (parked) PositionFence(fence, fence.preferredBounds, false);
        ShowWindow(fence.window, SW_SHOWNOACTIVATE);
    } else if (!IsWindowVisible(fence.window)) {
        ShowWindow(fence.window, SW_SHOWNOACTIVATE);
    }
    if (FenceIsCloaked(fence.window)) {
        const BOOL shown = FALSE;
        DwmSetWindowAttribute(fence.window, DWMWA_CLOAK, &shown, sizeof(shown));
    }
    if (!desktop::HostedOnDesktop(fence.window)) desktop::AttachToDesktop(fence.window);
    appearance::ApplyOpacity(fence.window, fence.fade.current);
    if ((fence.app.pinned || fence.app.peeking) && !GetParent(fence.window)) {
        SetWindowPos(fence.window, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    } else {
        const HWND window = fence.window;
        desktop::PlaceAboveHost(fence.app.desktopHost, std::span<const HWND>(&window, 1), false);
    }
    fence.holdingDesktop = false;
    if (UsesDesktopIcons(fence)) PlaceFenceIcons(fence);
}

void ToggleDesktopMode(Application& app, HWND focus = nullptr) {
    app.desktopMode = !app.desktopMode;
    for (const auto& fence : app.fences) {
        CheckMenuItem(fence->actions, desktopModeId, MF_BYCOMMAND |
                      (app.desktopMode ? MF_CHECKED : MF_UNCHECKED));
    }
    SyncDesktop(app, true);
    if (!app.desktopMode && focus) {
        SetForegroundWindow(focus);
    }
}

void InvalidateHeader(const Fence& fence, bool buttons = false);

void StopHeaderShade(Fence& fence) {
    if (!fence.headerShadeAnimating) return;
    KillTimer(fence.window, headerShadeTimer);
    fence.headerShadeAnimating = false;
}

void AnimateHeaderShade(Fence& fence, bool darken) {
    const int target = darken ? 100 : 0;
    if (fence.headerShade == target && !fence.headerShadeAnimating) return;
    fence.headerShadeFrom = fence.headerShade;
    fence.headerShadeTarget = target;
    fence.headerShadeStart = GetTickCount64();
    if (fence.headerShadeFrom == target ||
        !SetTimer(fence.window, headerShadeTimer, 16, nullptr)) {
        StopHeaderShade(fence);
        fence.headerShade = target;
        InvalidateHeader(fence, true);
        return;
    }
    fence.headerShadeAnimating = true;
}

void AdvanceHeaderShade(Fence& fence) {
    const auto duration = std::clamp<ULONGLONG>(fence.appearance.headerHoverDuration, 40, 1000);
    const auto elapsed = std::min<ULONGLONG>(duration, GetTickCount64() - fence.headerShadeStart);
    const double progress = static_cast<double>(elapsed) / duration;
    const double eased = progress * progress * (3.0 - 2.0 * progress);
    const int shade = fence.headerShadeFrom +
        static_cast<int>(std::lround((fence.headerShadeTarget - fence.headerShadeFrom) * eased));
    const bool finished = elapsed >= duration;
    if (finished) {
        StopHeaderShade(fence);
        fence.headerShade = fence.headerShadeTarget;
    } else if (shade == fence.headerShade) {
        return;
    } else {
        fence.headerShade = shade;
    }
    InvalidateHeader(fence, finished);
}

void UpdateTitle(const Fence& fence) {
    auto caption = fence.appearance.name.empty() ? fence.title : L"DeskFences · " + fence.appearance.name;
    if (!fence.portalRoot.empty()) {
        const auto& folder = fence.listing.folder.empty() ? fence.portalRoot : fence.listing.folder;
        const std::wstring_view path = folder.native();
        caption += L" · ";
        caption += fence.appearance.fullPath ? path : plugins::SearchName(path);
    }
    const auto title = caption + fence.status +
        (!fence.portalRoot.empty() && !fence.dropFolder ? L" · 拖放不可用" : L"") +
        (fence.saveFailed ? L" · 布局保存失败" : L"") + fence.mergeHint;
    const int needed = GetWindowTextLengthW(fence.window);
    std::wstring previous(static_cast<std::size_t>(std::max(needed, 0)) + 1, L'\0');
    const int length = GetWindowTextW(fence.window, previous.data(), static_cast<int>(previous.size()));
    if (length >= 0) previous.resize(static_cast<std::size_t>(length));
    if (previous == title) return;
    SetWindowTextW(fence.window, title.c_str());
    InvalidateHeader(fence);
}

int ScaleForFence(const Fence& fence, int pixels) {
    const UINT dpi = GetDpiForWindow(fence.window);
    return MulDiv(pixels, dpi ? static_cast<int>(dpi) : 96, 96);
}

int HeaderHeight(const Fence& fence) {
    const auto height = static_cast<int>(fence.appearance.headerHeight);
    return ScaleForFence(fence, height ? height : std::max(33, static_cast<int>(fence.appearance.titleSize) + 9));
}

bool Collapsed(const Fence& fence) { return fence.rolledUp && !fence.hoverExpanded; }

bool HeaderAnchoredBottom(const Fence& fence) {
    return fence.appearance.headerAtBottom && !Collapsed(fence);
}

RECT HeaderRect(const Fence& fence) {
    RECT area{};
    GetClientRect(fence.window, &area);
    const LONG height = std::min<LONG>(HeaderHeight(fence), std::max(0L, area.bottom - area.top));
    if (HeaderAnchoredBottom(fence)) area.top = area.bottom - height;
    else area.bottom = area.top + height;
    return area;
}

RECT HeaderButtonRect(const Fence& fence, bool add) {
    const RECT area = HeaderRect(fence);
    const int inset = ScaleForFence(fence, 8);
    const int control = ScaleForFence(fence, 24);
    const int top = area.top + (area.bottom - area.top - control) / 2;
    const int left = add ? area.right - inset - control : inset;
    return {left, top, left + control, top + control};
}

HWND HeaderButtonAt(const Fence& fence, POINT point) {
    const RECT more = HeaderButtonRect(fence, false);
    if (PtInRect(&more, point)) return fence.more;
    const RECT add = HeaderButtonRect(fence, true);
    if (PtInRect(&add, point)) return fence.addButton;
    return nullptr;
}

bool GridView(const layout::Appearance& style) { return style.iconGrid || style.itemView == layout::ItemView::Tiles; }
bool GridView(const Fence& fence) { return !TodoFence(fence) && GridView(fence.appearance); }

void PositionFence(Fence& fence, RECT bounds, bool redraw = true);
void ResizeFenceChildren(Fence& fence, bool redraw = true);
void RefreshRollup(Fence& fence);
void WarmItemIcons(Fence& fence);
int RowHeight(const Fence& fence);
void EnsureTodoView(Fence& fence);
void ReleaseTodoPlugins(Application& app);
void UnloadTodoPlugins(Application& app);
void CreateFenceFromTray(Application& app, HMONITOR monitor, bool todo = false);
void LoadTodoPlugin(Fence& fence);
bool PointerInsideRollup(const Fence& fence, POINT screen);

constexpr UINT todoEditId = WM_APP + 80;
constexpr UINT todoFocusId = WM_APP + 81;
constexpr UINT todoReloadId = WM_APP + 82;

void UpdateTodoCreationMenu(Fence& fence, bool available) {
    if (!fence.addMenu) return;
    const auto state = GetMenuState(fence.addMenu, todoCreateId, MF_BYCOMMAND);
    if (available && state == static_cast<UINT>(-1)) {
        AppendMenuW(fence.addMenu, MF_STRING, todoCreateId, L"新建待办围栏");
    } else if (!available && state != static_cast<UINT>(-1)) {
        DeleteMenu(fence.addMenu, todoCreateId, MF_BYCOMMAND);
    }
}

void RefreshOpenTodoFences(Application& app) {
    const bool available = plugins::TodoPluginAvailable(app.layoutFile);
    for (const auto& fence : app.fences) UpdateTodoCreationMenu(*fence, available);
    const bool hasTodo = std::any_of(app.fences.begin(), app.fences.end(),
        [](const auto& item) { return TodoFence(*item); });
    if (available && !hasTodo && app.fences.size() < layout::maxFences)
        CreateFenceFromTray(app, CursorMonitor(), true);
    ReleaseTodoPlugins(app);
}

void RaiseHoveredFence(Fence& fence) {
    std::array<HWND, layout::maxFences> ordered{};
    std::size_t count = 0;
    ordered[count++] = fence.window;
    for (const auto& other : fence.app.fences)
        if (other->window != fence.window) ordered[count++] = other->window;
    if (fence.app.desktopMode && !fence.app.pinned && !fence.app.peeking) {
        desktop::PlaceAboveHost(fence.app.desktopHost, std::span(ordered).first(count), false);
    } else {
        SetWindowPos(fence.window, fence.app.pinned || fence.app.peeking ? HWND_TOPMOST : HWND_TOP,
            0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOREDRAW);
    }
}

void StopRollupAnimation(Fence& fence) {
    if (!fence.rollupAnimating) return;
    KillTimer(fence.window, rollupFrameTimer);
    fence.rollupAnimating = false;
}

void RepaintDesktopArea(HWND parent, const RECT& screen);

void RepaintVacatedStrip(HWND window, const RECT& before) {
    const HWND parent = GetParent(window);
    RECT after{};
    if (!parent || !GetWindowRect(window, &after)) return;
    if (after.bottom - after.top >= before.bottom - before.top) return;
    RECT hole = before;
    if (after.top > before.top) hole.bottom = after.top;
    else hole.top = after.bottom;
    if (hole.bottom > hole.top && hole.right > hole.left) RepaintDesktopArea(parent, hole);
}

void AnimateRollup(Fence& fence, bool expand) {
    RECT current{};
    GetWindowRect(fence.window, &current);
    const int collapsed = HeaderHeight(fence);
    const RECT bounds = layout::FitToDisplay(fence.preferredBounds);
    const int expanded = std::max(collapsed,
        static_cast<int>(bounds.bottom - bounds.top));
    fence.hoverExpanded = expand;
    fence.rollupFrom = fence.rollupAnimating ? fence.rollupHeight :
        std::max(collapsed, static_cast<int>(current.bottom - current.top));
    fence.rollupTarget = expand ? expanded : collapsed;
    fence.rollupHeight = fence.rollupFrom;
    fence.rollupStart = GetTickCount64();
    if (!expand) {
        ShowWindow(fence.list, SW_HIDE);
        if (fence.tabs) ShowWindow(fence.tabs, SW_HIDE);
        if (fence.todoPluginView) ShowWindow(fence.todoPluginView, SW_HIDE);
    }
    fence.sidePane = {};
    fence.detailsHeader = {};
    if (expand) WarmItemIcons(fence);
    if (expand) RaiseHoveredFence(fence);

    if (fence.rollupFrom == fence.rollupTarget ||
        !SetTimer(fence.window, rollupFrameTimer, 16, nullptr)) {
        StopRollupAnimation(fence);
        RefreshRollup(fence);
        return;
    }
    fence.rollupAnimating = true;
    fence.rollupPaintTop = fence.appearance.headerAtBottom ? fence.rollupHeight : 0;
    const int width = bounds.right - bounds.left;
    const int top = fence.appearance.headerAtBottom ? bounds.bottom - fence.rollupHeight : bounds.top;
    fence.quietResize = true;
    desktop::MoveOnScreen(fence.window, bounds.left, top, width, fence.rollupHeight,
        SWP_NOACTIVATE | SWP_NOREDRAW);
    fence.quietResize = false;
    ResizeFenceChildren(fence, false);
    if (expand) {
        if (!fence.appearance.hideItems && !TodoFence(fence)) ShowWindow(fence.list, SW_SHOWNA);
        if (!fence.appearance.hideItems) EnsureTodoView(fence);
        if (fence.todoPluginView && !fence.appearance.hideItems) ShowWindow(fence.todoPluginView, SW_SHOWNA);
        if (fence.tabs) ShowWindow(fence.tabs, SW_SHOWNA);
    }
    // The first frame is almost entirely the title that is already on screen.
    // Painting the whole window here flashes its first icon row before the body grows.
    RECT revealed = fence.appearance.headerAtBottom
        ? RECT{0, 0, width, std::max(0, fence.rollupHeight - HeaderHeight(fence))}
        : RECT{0, HeaderHeight(fence), width, fence.rollupHeight};
    if (!IsRectEmpty(&revealed)) {
        RedrawWindow(fence.window, &revealed, nullptr,
            RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

void AdvanceRollup(Fence& fence) {
    const auto duration = std::clamp<ULONGLONG>(fence.appearance.rollupDuration, 40, 1000);
    const auto elapsed = std::min<ULONGLONG>(duration, GetTickCount64() - fence.rollupStart);
    const double progress = static_cast<double>(elapsed) / duration;
    const double remaining = 1.0 - progress;
    double eased = progress;
    switch (fence.appearance.rollupMotion) {
    case layout::RollupMotion::EaseOut:
        eased = 1.0 - remaining * remaining * remaining;
        break;
    case layout::RollupMotion::EaseIn:
        eased = progress * progress * progress;
        break;
    case layout::RollupMotion::Smooth:
        eased = progress * progress * (3.0 - 2.0 * progress);
        break;
    case layout::RollupMotion::Linear:
        break;
    default:
        eased = progress * progress * (3.0 - 2.0 * progress);
        break;
    }
    const int height = fence.rollupFrom +
        static_cast<int>(std::lround((fence.rollupTarget - fence.rollupFrom) * eased));
    if (elapsed >= duration) {
        StopRollupAnimation(fence);
        fence.rollupHeight = fence.rollupTarget;
        const RECT finalBounds = layout::FitToDisplay(fence.preferredBounds);
        const int finalTop = fence.appearance.headerAtBottom
            ? finalBounds.bottom - fence.rollupHeight : finalBounds.top;
        fence.quietResize = true;
        RECT covered{};
        GetWindowRect(fence.window, &covered);
        desktop::MoveOnScreen(fence.window, finalBounds.left, finalTop,
            finalBounds.right - finalBounds.left, fence.rollupHeight,
            SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW);
        RepaintVacatedStrip(fence.window, covered);
        fence.quietResize = false;
        ResizeFenceChildren(fence, false);
        if (!Collapsed(fence) && !fence.appearance.hideItems) EnsureTodoView(fence);
        ShowWindow(fence.list, Collapsed(fence) || fence.appearance.hideItems || TodoFence(fence) ? SW_HIDE : SW_SHOWNA);
        if (fence.todoPluginView) ShowWindow(fence.todoPluginView,
            Collapsed(fence) || fence.appearance.hideItems ? SW_HIDE : SW_SHOWNA);
        if (fence.tabs) ShowWindow(fence.tabs, Collapsed(fence) ? SW_HIDE : SW_SHOWNA);
        fence.rollupPaintTop = 0;
        // Each animation frame only fills the newly exposed strip, so an icon can
        // be left cut in half. One complete paint after the motion finishes restores it.
        RedrawWindow(fence.window, nullptr, nullptr,
            RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        return;
    }
    if (height == fence.rollupHeight) return;
    fence.rollupHeight = height;
    RECT current{};
    if (!GetWindowRect(fence.window, &current)) return;
    const RECT bounds = layout::FitToDisplay(fence.preferredBounds);
    const int top = fence.appearance.headerAtBottom ? bounds.bottom - height : bounds.top;
    const int width = bounds.right - bounds.left;
    fence.quietResize = true;
    // Keep the pixels already drawn. Discarding them repaints the first icon row
    // on every growth step, and the solid fill shows through before the wallpaper.
    desktop::MoveOnScreen(fence.window, bounds.left, top, width, height,
        SWP_NOACTIVATE | SWP_NOREDRAW);
    RepaintVacatedStrip(fence.window, current);
    fence.quietResize = false;
    const int grown = fence.appearance.headerAtBottom
        ? std::max(0, static_cast<int>(current.top) - top)
        : std::max(0, height - static_cast<int>(current.bottom - current.top));
    RECT listWindow{};
    GetWindowRect(fence.list, &listWindow);
    POINT listOrigin{listWindow.left, listWindow.top};
    ScreenToClient(fence.window, &listOrigin);
    const int rowOverlap = RowHeight(fence);
    RECT revealed = fence.appearance.headerAtBottom
        ? RECT{0, 0, width, std::min(height, grown + rowOverlap)}
        : RECT{0, std::max<LONG>(listOrigin.y, static_cast<int>(current.bottom - current.top) - rowOverlap), width, height};
    fence.rollupPaintTop = fence.appearance.headerAtBottom
        ? std::max(0, grown - rowOverlap) : std::max(0, height - grown);
    if (!IsRectEmpty(&revealed)) {
        RedrawWindow(fence.window, &revealed, nullptr,
            RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        // The child paints a complete off-screen frame. Invalidating it explicitly
        // makes the whole row available when the growth boundary crosses an icon.
        RedrawWindow(fence.list, nullptr, nullptr,
            RDW_INVALIDATE | RDW_NOERASE | RDW_UPDATENOW);
    }
}

void DrawFenceItem(Fence& fence, const DRAWITEMSTRUCT& item, bool backgroundPainted = false);
void UpdateSidePane(Fence& fence);
void SortFence(Fence& fence);
void WatchManagedFiles(Fence& fence);
void RefreshManagedFiles(Fence& fence);

const portal::Entry* PortalEntry(const Fence& fence, LRESULT row) {
    const auto index = SendMessageW(fence.list, LB_GETITEMDATA, row, 0);
    return index >= 0 && static_cast<std::size_t>(index) < fence.listing.entries.size()
        ? &fence.listing.entries[index] : nullptr;
}

COLORREF BlendColor(COLORREF base, COLORREF target, int percent) {
    const auto blend = [percent](int from, int to) { return (from * (100 - percent) + to * percent) / 100; };
    return RGB(blend(GetRValue(base), GetRValue(target)), blend(GetGValue(base), GetGValue(target)),
               blend(GetBValue(base), GetBValue(target)));
}

void PaintFill(HDC dc, const RECT& rect, COLORREF color) {
    const auto previous = SetDCBrushColor(dc, color);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, previous);
}

// Compose into a bitmap first. Painting the body color and then the header
// straight to the window makes the title bar flash on every hover redraw.
void BufferedPaint(HDC target, const RECT& rect, const std::function<void(HDC)>& draw) {
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    HDC memory = width > 0 && height > 0 ? CreateCompatibleDC(target) : nullptr;
    HBITMAP bitmap = memory ? CreateCompatibleBitmap(target, width, height) : nullptr;
    if (!memory || !bitmap) {
        if (memory) DeleteDC(memory);
        if (bitmap) DeleteObject(bitmap);
        draw(target);
        return;
    }
    const auto previous = SelectObject(memory, bitmap);
    SetWindowOrgEx(memory, rect.left, rect.top, nullptr);
    draw(memory);
    BitBlt(target, rect.left, rect.top, width, height, memory, rect.left, rect.top, SRCCOPY);
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void UpdateFrostTexture(Fence& fence) {
    fence.frosted = {};
    fence.frostedHeader = {};
    if (!fence.frost || !fence.frost->ready.load(std::memory_order_acquire)) return;
    if (fence.appearance.material == layout::Material::Acrylic) fence.frosted = fence.frost->image;
    const COLORREF tint = fence.appearance.background == layout::systemFenceColor
        ? RGB(21, 34, 58) : fence.appearance.background;
    const COLORREF overlay = appearance::TextColor(tint) == RGB(0, 0, 0) ? RGB(255, 255, 255) : RGB(0, 0, 0);
    for (auto& pixel : fence.frosted.pixels) {
        const auto source = RGB((pixel >> 16) & 255, (pixel >> 8) & 255, pixel & 255);
        const auto softened = BlendColor(source, overlay, 39);
        const auto toned = BlendColor(softened, tint, 40);
        pixel = (std::uint32_t(GetRValue(toned)) << 16) | (std::uint32_t(GetGValue(toned)) << 8) | GetBValue(toned);
    }
    if (fence.appearance.headerOpacity < 100 && fence.frost && !fence.frost->image.pixels.empty()) {
        fence.frostedHeader = fence.frost->image;
        const auto unpack = [](std::uint32_t pixel) { return RGB((pixel >> 16) & 255, (pixel >> 8) & 255, pixel & 255); };
        for (std::size_t i = 0; i < fence.frostedHeader.pixels.size(); ++i) {
            const auto color = BlendColor(unpack(fence.frost->image.pixels[i]), fence.headerColor, fence.appearance.headerOpacity);
            fence.frostedHeader.pixels[i] = (std::uint32_t(GetRValue(color)) << 16) | (std::uint32_t(GetGValue(color)) << 8) | GetBValue(color);
        }
    }
}

void UpdateBackdrop(Fence& fence, bool refresh) {
    const HMONITOR monitor = fence.useWallpaper ? MonitorFromWindow(fence.window, MONITOR_DEFAULTTONEAREST) : nullptr;
    if (!refresh && fence.frostMonitor == monitor) return;
    fence.frostMonitor = monitor;
    fence.frost.reset();
    if (monitor) {
        auto& cache = fence.app.backdrops;
        const auto existing = cache.find(monitor);
        if (existing != cache.end()) {
            fence.frost = existing->second;
        } else {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(monitor, &info)) {
                if (cache.size() >= layout::maxDisplayProfiles) cache.erase(cache.begin());
                fence.frost = wallpaper::StartBackdrop(info.rcMonitor,
                    fence.app.tray ? fence.app.tray : fence.window, backdropReady);
                if (fence.frost) cache.emplace(monitor, fence.frost);
            }
        }
    }
    UpdateFrostTexture(fence);
}

void RepaintBackdrops(Application& app, bool reset) {
    if (reset) app.backdrops.clear();
    for (const auto& fence : app.fences) {
        if (!fence->useWallpaper) continue;
        if (reset) UpdateBackdrop(*fence, true);
        else UpdateFrostTexture(*fence);
        RedrawWindow(fence->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

void PaintSurface(const Fence& fence, HDC dc, HWND surface, const RECT& rect, COLORREF fallback, bool heading = false) {
    const auto& image = heading ? fence.frostedHeader : fence.frosted;
    const int destWidth = rect.right - rect.left, destHeight = rect.bottom - rect.top;
    if (destWidth <= 0 || destHeight <= 0) return;
    if (image.pixels.empty() || !fence.frost || image.width < 1 || image.height < 1) {
        PaintFill(dc, rect, fallback);
        return;
    }
    POINT origin{};
    ClientToScreen(surface, &origin);
    RECT monitor = fence.frost->monitor;
    OffsetRect(&monitor, -origin.x, -origin.y);
    const int width = monitor.right - monitor.left, height = monitor.bottom - monitor.top;
    if (width <= 0 || height <= 0) {
        PaintFill(dc, rect, fallback);
        return;
    }
    // Match the common wallpaper Fill mode and keep the picture anchored to the monitor.
    const int scaledWidth = std::max(width, MulDiv(height, image.width, image.height));
    const int scaledHeight = std::max(height, MulDiv(width, image.height, image.width));
    const int left = monitor.left - (scaledWidth - width) / 2;
    const int top = monitor.top - (scaledHeight - height) / 2;
    // Sample the strip directly. Stretching the whole monitor with HALFTONE fails on a
    // thin newly exposed row, and the failed paint was then filled with black.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = destWidth;
    info.bmiHeader.biHeight = -destHeight;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HDC memory = CreateCompatibleDC(dc);
    const HBITMAP bitmap = memory ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        PaintFill(dc, rect, fallback);
        return;
    }
    auto* pixels = static_cast<std::uint32_t*>(bits);
    for (int y = 0; y < destHeight; ++y) {
        int sourceY = static_cast<int>((static_cast<long long>(rect.top + y - top) * image.height) / scaledHeight);
        sourceY = std::clamp(sourceY, 0, image.height - 1);
        const auto* row = image.pixels.data() + static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(image.width);
        auto* out = pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(destWidth);
        for (int x = 0; x < destWidth; ++x) {
            int sourceX = static_cast<int>((static_cast<long long>(rect.left + x - left) * image.width) / scaledWidth);
            sourceX = std::clamp(sourceX, 0, image.width - 1);
            out[x] = row[sourceX] | 0xFF000000;
        }
    }
    const auto previous = SelectObject(memory, bitmap);
    BitBlt(dc, rect.left, rect.top, destWidth, destHeight, memory, 0, 0, SRCCOPY);
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void UpdateFenceFonts(Fence& fence) {
    const auto font = [&fence](int size, int weight, bool italic = false, const wchar_t* face = L"Segoe UI") {
        return CreateFontW(-ScaleForFence(fence, size), 0, 0, 0, weight, italic, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
    };
    const auto titleSize = fence.appearance.headerHeight ?
        std::min(fence.appearance.titleSize, fence.appearance.headerHeight - 4) : fence.appearance.titleSize;
    if (const auto heading = font(titleSize, fence.appearance.titleBold ? FW_BOLD : FW_NORMAL,
                                  fence.appearance.titleItalic, fence.appearance.titleFont.empty() ? L"Segoe UI" :
                                      fence.appearance.titleFont.c_str())) {
        if (fence.headingFont) DeleteObject(fence.headingFont);
        fence.headingFont = heading;
    }
    if (const auto body = font(13, FW_NORMAL)) {
        const auto previous = std::exchange(fence.bodyFont, body);
        SendMessageW(fence.list, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
        if (fence.tabs) SendMessageW(fence.tabs, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
        if (previous) DeleteObject(previous);
    }
    const auto update = [&](HFONT& target,const layout::ItemStyle& style) {
        const auto created = font(style.size,style.bold ? FW_BOLD : FW_NORMAL,style.italic,
            style.font.empty() ? L"Segoe UI" : style.font.c_str());
        if (created) {
            if (target) DeleteObject(target);
            target = created;
        }
    };
    update(fence.referenceFont,fence.appearance.referenceStyle);
    update(fence.managedFont,fence.appearance.managedStyle);
    update(fence.desktopFont,fence.appearance.desktopStyle);
}

void OverlayColor(HDC dc, const RECT& rect, COLORREF color, int percent) {
    if (percent <= 0 || IsRectEmpty(&rect)) return;
    if (percent >= 100) {
        PaintFill(dc, rect, color);
        return;
    }
    const int width = rect.right - rect.left, height = rect.bottom - rect.top;
    const HDC memory = CreateCompatibleDC(dc);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HBITMAP bitmap = memory ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        return;
    }
    const auto pixel = (std::uint32_t(GetRValue(color)) << 16) | (std::uint32_t(GetGValue(color)) << 8) | GetBValue(color);
    std::fill_n(static_cast<std::uint32_t*>(bits), static_cast<std::size_t>(width) * height, pixel);
    const auto previous = SelectObject(memory, bitmap);
    const BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(percent * 255 / 100), 0};
    AlphaBlend(dc, rect.left, rect.top, width, height, memory, 0, 0, width, height, blend);
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void PaintHeaderSurface(const Fence& fence, HDC dc, HWND, const RECT& rect) {
    const int amount = fence.menuOpen ? 100 : fence.headerShade;
    const int blend = amount * static_cast<int>(fence.appearance.headerHoverOpacity) / 100;
    PaintFill(dc, rect, BlendColor(fence.headerColor, fence.headerHoverColor, blend));
}

void DrawHeaderGlyph(const Fence& fence, HDC dc, HWND button, const RECT& rect);

void DrawHeader(Fence& fence, HDC dc) {
    const RECT header = HeaderRect(fence);
    PaintHeaderSurface(fence, dc, fence.window, header);
    const int saved = SaveDC(dc);
    SelectObject(dc, fence.headingFont ? fence.headingFont : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fence.appearance.titleColor == layout::systemFenceColor ? fence.headerText : fence.appearance.titleColor);
    const int length = GetWindowTextLengthW(fence.window);
    std::wstring title(static_cast<std::size_t>(std::max(length, 0)) + 1, L'\0');
    const int copied = GetWindowTextW(fence.window, title.data(), static_cast<int>(title.size()));
    if (copied > 0) title.resize(static_cast<std::size_t>(copied));
    else title.clear();
    std::wstring_view text(title);
    if (!fence.dragHint.empty()) text = fence.dragHint;
    constexpr std::wstring_view prefix = L"DeskFences · ";
    if (text.starts_with(prefix)) text.remove_prefix(prefix.size());
    std::wstring shown(text);
    if (fence.dragHint.empty() && fence.titleHovered && fence.desktopPage) {
        shown += L" · 第 " + std::to_wstring(fence.desktopPage + 1);
        for (const auto page : fence.mirroredPages) shown += L"、" + std::to_wstring(page + 1);
        shown += L" 页";
    }
    text = shown;
    const bool showTitle = fence.appearance.titleVisibility == layout::TitleVisibility::Always ||
        (fence.appearance.titleVisibility == layout::TitleVisibility::Hover && (fence.hovered || fence.menuOpen));
    if (showTitle || fence.saveFailed || !fence.mergeHint.empty() || !fence.dragHint.empty()) {
        const int margin = ScaleForFence(fence, 38);
        RECT label{header.left + margin, header.top, header.right - margin, header.bottom};
        const auto alignment = fence.appearance.titleAlignment;
        const UINT align = alignment == layout::TitleAlignment::Left ? DT_LEFT :
            alignment == layout::TitleAlignment::Center ? DT_CENTER : DT_RIGHT;
        DrawTextW(dc, text.data(), static_cast<int>(text.size()), &label,
                  align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    const auto drawButton = [&](HWND button, const RECT& rect) {
        const bool highlighted = button == fence.hotHeaderButton || button == fence.pressedHeaderButton;
        if (highlighted) {
            SelectObject(dc, GetStockObject(DC_BRUSH));
            SelectObject(dc, GetStockObject(NULL_PEN));
            SetDCBrushColor(dc, BlendColor(fence.headerColor, fence.headerText, 16));
            const int radius = ScaleForFence(fence, 9);
            RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
        }
        DrawHeaderGlyph(fence, dc, button, rect);
    };
    drawButton(fence.more, HeaderButtonRect(fence, false));
    drawButton(fence.addButton, HeaderButtonRect(fence, true));
    RestoreDC(dc, saved);
    if (!Collapsed(fence) && fence.appearance.dividerWidth) {
        const int thickness = std::max(1, ScaleForFence(fence, fence.appearance.dividerWidth));
        const int inset = ScaleForFence(fence, 12);
        RECT dividing = fence.appearance.headerAtBottom
            ? RECT{header.left + inset, header.top, header.right - inset, header.top + thickness}
            : RECT{header.left + inset, header.bottom - thickness, header.right - inset, header.bottom};
        PaintFill(dc, dividing, fence.appearance.dividerColor == layout::systemFenceColor
            ? BlendColor(fence.headerColor, fence.headerText, 18) : fence.appearance.dividerColor);
    }
}

void DrawHeaderGlyph(const Fence& fence, HDC dc, HWND button, const RECT& rect) {
    const int x = (rect.left + rect.right) / 2;
    const int y = (rect.top + rect.bottom) / 2;
    const int span = ScaleForFence(fence, 5);
    const int line = std::max(1, ScaleForFence(fence, 1));
    if (button == fence.more) {
        for (int offset : {-2 * line, 0, 2 * line}) {
            PaintFill(dc, {x - span, y + offset, x + span + 1, y + offset + line}, fence.headerText);
        }
    } else {
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, fence.headerText);
        MoveToEx(dc, x - span, y, nullptr);
        LineTo(dc, x + span + 1, y);
        MoveToEx(dc, x, y - span, nullptr);
        LineTo(dc, x, y + span + 1);
    }
}

void DrawFenceTab(const Fence& fence, const DRAWITEMSTRUCT& item) {
    std::array<wchar_t, layout::maxFenceNameLength + 1> title{};
    TCITEMW tab{};
    tab.mask = TCIF_TEXT;
    tab.pszText = title.data();
    tab.cchTextMax = static_cast<int>(title.size());
    if (!TabCtrl_GetItem(fence.tabs, item.itemID, &tab)) return;
    const bool selected = TabCtrl_GetCurSel(fence.tabs) == static_cast<int>(item.itemID);
    const auto color = BlendColor(fence.bodyColor, fence.backgroundText, selected ? 25 : 10);
    const int saved = SaveDC(item.hDC);
    SelectObject(item.hDC, GetStockObject(DC_BRUSH));
    SelectObject(item.hDC, GetStockObject(NULL_PEN));
    SetDCBrushColor(item.hDC, color);
    RECT rect = item.rcItem;
    InflateRect(&rect, -1, -2);
    const auto radius = ScaleForFence(fence, 8);
    RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, appearance::TextColor(color));
    if (fence.bodyFont) SelectObject(item.hDC, fence.bodyFont);
    InflateRect(&rect, -ScaleForFence(fence, 4), 0);
    DrawTextW(item.hDC, title.data(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &rect);
    RestoreDC(item.hDC, saved);
}

void PaintFenceTabs(const Fence& fence, HDC dc) {
    RECT frame{};
    GetClientRect(fence.tabs, &frame);
    PaintSurface(fence, dc, fence.tabs, frame, fence.bodyColor);
    const int count = TabCtrl_GetItemCount(fence.tabs);
    for (int index = 0; index < count; ++index) {
        DRAWITEMSTRUCT item{};
        item.itemID = static_cast<UINT>(index);
        item.hDC = dc;
        if (GetFocus() == fence.tabs && TabCtrl_GetCurFocus(fence.tabs) == index) item.itemState = ODS_FOCUS;
        if (TabCtrl_GetItemRect(fence.tabs, index, &item.rcItem)) DrawFenceTab(fence, item);
    }
}

LRESULT FenceHitTest(const Fence& fence, LPARAM location) {
    POINT point{GET_X_LPARAM(location), GET_Y_LPARAM(location)};
    // A desktop child receives its parent's client coordinates, not screen coordinates.
    if (!GetParent(fence.window)) ScreenToClient(fence.window, &point);
    else MapWindowPoints(GetParent(fence.window), fence.window, &point, 1);
    RECT area{};
    GetClientRect(fence.window, &area);
    if (fence.appearance.locked) return HTCLIENT;
    const int edge = ScaleForFence(fence, 6);
    if (!Collapsed(fence)) {
        const bool left = point.x < edge;
        const bool right = point.x >= area.right - edge;
        if (point.y < edge) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
        if (point.y >= area.bottom - edge) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
        if (left || right) return left ? HTLEFT : HTRIGHT;
    }
    const RECT header = HeaderRect(fence);
    const bool inHeader = point.y >= header.top && point.y < header.bottom;
    if (inHeader && !HeaderButtonAt(fence, point)) return HTCAPTION;
    return HTCLIENT;
}

int IconPixels(const Fence& fence) {
    return std::clamp(ScaleForFence(fence, static_cast<int>(fence.appearance.iconSize)), 8, 128);
}

int RowHeight(const Fence& fence) {
    if (TodoFence(fence)) return std::max(ScaleForFence(fence, 30),
        ScaleForFence(fence, static_cast<int>(fence.appearance.referenceStyle.size) + 14));
    const int textHeight = ScaleForFence(fence, static_cast<int>(std::max(
        fence.appearance.referenceStyle.size, std::max(fence.appearance.managedStyle.size,
                  fence.appearance.desktopStyle.size))) + 6);
    if (fence.appearance.iconGrid) return IconPixels(fence) + std::max(ScaleForFence(fence, 47), textHeight * 2 + ScaleForFence(fence, 8));
    if (fence.appearance.itemView == layout::ItemView::Content || fence.appearance.itemView == layout::ItemView::Tiles)
        return std::max(textHeight * 2 + ScaleForFence(fence,8), IconPixels(fence) + ScaleForFence(fence,10));
    return std::max(std::max(textHeight, ScaleForFence(fence, fence.appearance.compactItems ? 20 : 27)),
        std::min(IconPixels(fence), fence.appearance.compactItems ? ScaleForFence(fence, 18) : 128) + ScaleForFence(fence, 6));
}

void UpdateRowHeight(Fence& fence) {
    SendMessageW(fence.list, LB_SETITEMHEIGHT, 0, RowHeight(fence));
    InvalidateRect(fence.list, nullptr, TRUE);
}

void StopFade(Fence& fence) {
    if (fence.fade.waiting) KillTimer(fence.window, fadeDelayTimer);
    if (fence.fade.animating) KillTimer(fence.window, fadeFrameTimer);
    fence.fade.waiting = false;
    fence.fade.animating = false;
    fence.fade.target = fence.fade.current;
}

void CancelFadeTracking(Fence& fence) {
    if (fence.fade.tracked && IsWindow(fence.fade.tracked)) {
        TRACKMOUSEEVENT tracking{sizeof(tracking), static_cast<DWORD>(TME_CANCEL | TME_LEAVE |
            (fence.fade.nonClient ? TME_NONCLIENT : 0)), fence.fade.tracked, 0};
        TrackMouseEvent(&tracking);
    }
    fence.fade.tracked = nullptr;
}

bool FadeVisible(const Fence& fence) {
    return IsWindowVisible(fence.window) && !IsIconic(fence.window);
}

void ArmFadeTracking(Fence& fence, HWND from, bool nonClient) {
    // A modal dialog disables the fence. Tracking its covered children immediately
    // posts another leave message and can starve painting in the modal loop.
    if (!IsWindowEnabled(fence.window) || !IsWindowVisible(from)) {
        CancelFadeTracking(fence);
        return;
    }
    if (from == fence.fade.tracked && nonClient == fence.fade.nonClient) return;
    CancelFadeTracking(fence);
    TRACKMOUSEEVENT tracking{sizeof(tracking), static_cast<DWORD>(TME_LEAVE |
        (nonClient ? TME_NONCLIENT : 0)), from, 0};
    if (TrackMouseEvent(&tracking)) {
        fence.fade.tracked = from;
        fence.fade.nonClient = nonClient;
    }
}

bool FadeActive(Fence& fence) {
    if (fence.app.peeking || fence.menuOpen || fence.sizingFrame) return true;
    const HWND foreground = GetForegroundWindow();
    if (foreground && GetAncestor(foreground, GA_ROOTOWNER) == fence.window) return true;
    POINT point{};
    if (!GetCursorPos(&point)) return false;
    const HWND hit = WindowFromPoint(point);
    if (!hit || GetAncestor(hit, GA_ROOT) != fence.window) return false;
    if (!fence.fade.tracked) {
        if (hit == fence.window) {
            ArmFadeTracking(fence, hit, FenceHitTest(fence, MAKELPARAM(point.x, point.y)) != HTCLIENT);
        } else if (hit == fence.list || hit == fence.tabs || hit == fence.more || hit == fence.addButton) {
            ArmFadeTracking(fence, hit, false);
        }
    }
    return true;
}

void TransitionFade(Fence& fence, std::uint32_t target, bool immediate = false) {
    auto& fade = fence.fade;
    if (!immediate && fade.animating && fade.target == target) return;
    if (fade.animating) {
        KillTimer(fence.window, fadeFrameTimer);
        fade.animating = false;
    }
    fade.target = target;
    if (fade.current == fade.target) return;
    if (!immediate && SetTimer(fence.window, fadeFrameTimer, 16, nullptr)) {
        fade.from = fade.current;
        fade.start = GetTickCount64();
        fade.animating = true;
    } else if (appearance::ApplyOpacity(fence.window, target)) {
        fade.current = target;
    } else {
        fade.target = fade.current;
    }
}

void UpdateFade(Fence& fence, bool immediate, bool hover) {
    if (!fence.appearance.fadeWhenIdle) return;
    auto& fade = fence.fade;
    if (!FadeVisible(fence)) {
        StopFade(fence);
        CancelFadeTracking(fence);
        return;
    }
    if (hover || FadeActive(fence)) {
        if (fade.waiting) {
            KillTimer(fence.window, fadeDelayTimer);
            fade.waiting = false;
        }
        TransitionFade(fence, fence.appearance.opacity, immediate);
    } else if (!fade.waiting && fade.target != appearance::IdleOpacity(fence.appearance.opacity)) {
        fade.waiting = SetTimer(fence.window, fadeDelayTimer, 350, nullptr) != 0;
        if (!fade.waiting) TransitionFade(fence, appearance::IdleOpacity(fence.appearance.opacity));
    }
}

void InvalidateHeader(const Fence& fence, bool) {
    const RECT header = HeaderRect(fence);
    InvalidateRect(fence.window, &header, FALSE);
}

void UpdateHeaderButtonHover(Fence& fence, HWND hit) {
    const HWND next = hit == fence.more || hit == fence.addButton ? hit : nullptr;
    if (next == fence.hotHeaderButton) return;
    fence.hotHeaderButton = next;
    InvalidateHeader(fence);
}

void FadeMouseMove(Fence& fence, HWND from, bool nonClient) {
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    for (const auto& other : fence.app.fences) {
        if (other.get() != &fence && PointerInsideRollup(*other, cursor)) return;
    }
    ArmFadeTracking(fence, from, nonClient);
    POINT local = cursor;
    ScreenToClient(fence.window, &local);
    UpdateHeaderButtonHover(fence, HeaderButtonAt(fence, local));
    const RECT header = HeaderRect(fence);
    const bool titleHovered = local.y >= header.top && local.y < header.bottom;
    if (fence.titleHovered != titleHovered) {
        fence.titleHovered = titleHovered;
        InvalidateHeader(fence);
    }
    if (!fence.hovered) {
        fence.hovered = true;
        AnimateHeaderShade(fence, true);
        InvalidateHeader(fence);
    }
    if (Collapsed(fence) && fence.appearance.expandOnHover && !fence.showingRollupHint && !fence.sizingFrame &&
        (!fence.rollupAnimating || !fence.hoverExpanded)) {
        AnimateRollup(fence, true);
    }
    if (!fence.appearance.fadeWhenIdle) return;
    if (fence.fade.waiting || fence.fade.target != fence.appearance.opacity) {
        UpdateFade(fence, false, true);
    }
}

void FadeMouseLeave(Fence& fence, HWND from, bool nonClient) {
    if (fence.fade.tracked == from && fence.fade.nonClient == nonClient) {
        fence.fade.tracked = nullptr;
        PostMessageW(fence.window, pointerRecheck, 0, 0);
    }
}

bool PointerInsideRollup(const Fence& fence, POINT screen) {
    if (!fence.rolledUp || (!fence.hoverExpanded && !fence.rollupAnimating)) return false;
    const RECT logical = layout::FitToDisplay(fence.preferredBounds);
    return PtInRect(&logical, screen) != FALSE;
}

void ResetPointer(Fence& fence) {
    KillTimer(fence.window, rollupPointerTimer);
    UpdateHeaderButtonHover(fence, nullptr);
    if (fence.titleHovered) {
        fence.titleHovered = false;
        InvalidateHeader(fence);
    }
    if (fence.hovered) {
        fence.hovered = false;
        if (!fence.menuOpen) AnimateHeaderShade(fence, false);
        InvalidateHeader(fence);
    }
    if (fence.hoverExpanded || fence.rollupAnimating) {
        fence.hoverExpanded = false;
        if (fence.rolledUp) AnimateRollup(fence, false);
        else StopRollupAnimation(fence);
    }
}

void HandleFadeTimer(Fence& fence, WPARAM timer) {
    auto& fade = fence.fade;
    if (timer == fadeDelayTimer && fade.waiting) {
        KillTimer(fence.window, fadeDelayTimer);
        fade.waiting = false;
        if (FadeVisible(fence) && !FadeActive(fence)) {
            TransitionFade(fence, appearance::IdleOpacity(fence.appearance.opacity));
        }
    } else if (timer == fadeFrameTimer && fade.animating) {
        const auto elapsed = GetTickCount64() - fade.start;
        const auto opacity = appearance::FadeOpacity(fade.from, fade.target, elapsed);
        if (opacity != fade.current && appearance::ApplyOpacity(fence.window, opacity)) {
            fade.current = opacity;
        }
        if (elapsed >= appearance::fadeDuration) {
            KillTimer(fence.window, fadeFrameTimer);
            fade.animating = false;
            fade.target = fade.current;
        }
    }
}

struct GridMetrics {
    RECT bounds{};
    int columns;
    int height;
    int items;
    int page;
    int rail;

    int Rows() const { return (items + columns - 1) / columns; }
    int LastStart() const { return std::max(0, Rows() - page); }
    LONG Edge(int column) const { return (bounds.right - rail) * column / columns; }
    RECT Thumb(int top) const {
        const LONG length = std::min(bounds.bottom, std::max<LONG>(20, bounds.bottom * page / std::max(page, Rows())));
        const LONG position = MulDiv(std::max(0L, bounds.bottom - length), top, std::max(1, LastStart()));
        return {bounds.right - rail + 2, position, bounds.right - 2, position + length};
    }
    RECT Item(int index, int top) const {
        const auto column = index % columns;
        const auto y = (index / columns - top) * height;
        return {Edge(column), y, Edge(column + 1), y + height};
    }
};

GridMetrics MeasureGrid(const Fence& fence) {
    RECT rect{};
    GetClientRect(fence.list, &rect);
    const int target = fence.appearance.iconGrid ? std::max(ScaleForFence(fence, 104), IconPixels(fence) + ScaleForFence(fence, 24))
        : std::max(ScaleForFence(fence, 174), IconPixels(fence) + ScaleForFence(fence, 116));
    const auto height = RowHeight(fence);
    const int rail = std::min(static_cast<int>(rect.right), ScaleForFence(fence, 10));
    return {rect, std::max(1, (static_cast<int>(rect.right) - rail) / std::max(1, target)), height,
        std::max(0, static_cast<int>(SendMessageW(fence.list, LB_GETCOUNT, 0, 0))),
        std::max(1, static_cast<int>(rect.bottom) / height), rail};
}

void DrawEmptyState(const Fence& fence,HDC dc,RECT bounds) {
    const int saved=SaveDC(dc);
    if (fence.bodyFont) SelectObject(dc,fence.bodyFont);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,fence.backgroundText);
    const int top=std::max(0L,(bounds.bottom-ScaleForFence(fence,90))/2);
    RECT title{bounds.left,top,bounds.right,top+ScaleForFence(fence,24)};
    DrawTextW(dc,L"这里还没有文件",-1,&title,DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    bounds.top=title.bottom+ScaleForFence(fence,8);
    bounds.left+=ScaleForFence(fence,12);
    bounds.right-=ScaleForFence(fence,12);
    SetTextColor(dc,BlendColor(fence.backgroundText,fence.bodyColor,22));
    DrawTextW(dc,L"点击右上角＋添加文件\n拖入显示在围栏，Ctrl 添加引用，Alt 移入围栏文件夹",-1,&bounds,DT_CENTER | DT_WORDBREAK);
    RestoreDC(dc,saved);
}

void PaintGrid(Fence& fence, HDC dc) {
    const auto grid = MeasureGrid(fence);
    fence.firstGridRow = std::clamp(fence.firstGridRow, 0, grid.LastStart());
    PaintSurface(fence, dc, fence.list, grid.bounds, fence.bodyColor);
    if (!grid.items) DrawEmptyState(fence,dc,grid.bounds);
    if (grid.LastStart() > 0 && (fence.hovered || fence.menuOpen)) {
        PaintFill(dc, grid.Thumb(fence.firstGridRow), BlendColor(fence.bodyColor, fence.backgroundText, 36));
    }
    const auto caret = SendMessageW(fence.list, LB_GETCARETINDEX, 0, 0);
    const int start = fence.firstGridRow * grid.columns;
    const int end = std::min(grid.items, start + (grid.page + 1) * grid.columns);
    for (int index = start; index < end; ++index) {
        DRAWITEMSTRUCT item{};
        item.hwndItem = fence.list;
        item.hDC = dc;
        item.itemID = static_cast<UINT>(index);
        item.rcItem = grid.Item(index, fence.firstGridRow);
        if (SendMessageW(fence.list,LB_GETSEL,index,0) > 0) item.itemState |= ODS_SELECTED;
        if (caret == index && GetFocus() == fence.list) item.itemState |= ODS_FOCUS;
        DrawFenceItem(fence, item, true);
        // The item being moved about the fence is shown faded where it started.
        if (fence.reorderOver >= 0 && index == fence.reorderFrom)
            PaintFill(dc, item.rcItem, BlendColor(fence.bodyColor, fence.backgroundText, 28));
    }
    if (fence.reorderOver >= 0) {
        // The moved item will go in front of the one the pointer is over, or after the last one
        // when the pointer is on its right half. Items run left to right, then down, so the mark is
        // an upright line on the left edge of that item, and on the right edge of the last one.
        const int over = fence.reorderOver;
        const bool end = over >= grid.items;
        RECT place = grid.Item(std::clamp(end ? over - 1 : over, 0, std::max(0, grid.items - 1)), fence.firstGridRow);
        const LONG x = end ? place.right - 3 : place.left;
        RECT line{x, place.top + ScaleForFence(fence, 6), x + 3, place.bottom - ScaleForFence(fence, 6)};
        PaintFill(dc, line, GetSysColor(COLOR_HIGHLIGHT));
    }
}

void PaintGridBuffered(Fence& fence, HDC target) {
    RECT client{};
    GetClientRect(fence.list, &client);
    BufferedPaint(target, client, [&](HDC memory) {
        PaintGrid(fence, memory);
    });
}

std::optional<LRESULT> GridMessage(Fence& fence, UINT message, WPARAM wParam, LPARAM lParam) {
    const HWND window = fence.list;
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(window, &paint);
        // Render the complete list into an off-screen bitmap. A growth boundary can
        // pass through an icon, so painting only the invalid strip leaves gaps.
        PaintGridBuffered(fence, dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: PaintGrid(fence, reinterpret_cast<HDC>(wParam)); return 0;
    case LB_GETITEMRECT: {
        const auto grid = MeasureGrid(fence);
        if (!lParam || wParam >= static_cast<WPARAM>(grid.items)) return LB_ERR;
        *reinterpret_cast<RECT*>(lParam) = grid.Item(static_cast<int>(wParam), fence.firstGridRow);
        return 0;
    }
    case WM_MOUSEWHEEL: case WM_VSCROLL: {
        const auto grid = MeasureGrid(fence);
        int top = fence.firstGridRow;
        if (message == WM_MOUSEWHEEL) top -= 3 * GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
        else switch (LOWORD(wParam)) {
        case SB_LINEUP: --top; break;
        case SB_LINEDOWN: ++top; break;
        case SB_PAGEUP: top -= grid.page; break;
        case SB_PAGEDOWN: top += grid.page; break;
        case SB_TOP: top = 0; break;
        case SB_BOTTOM: top = grid.LastStart(); break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO scroll{};
            scroll.cbSize = sizeof(scroll);
            scroll.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(window, SB_VERT, &scroll)) top = scroll.nTrackPos;
            break;
        }
        }
        fence.firstGridRow = std::clamp(top, 0, grid.LastStart());
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        const auto grid = MeasureGrid(fence);
        const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        if (x < 0 || y < 0 || x >= grid.bounds.right || y >= grid.bounds.bottom) return std::nullopt;
        if (x >= grid.Edge(grid.columns)) {
            if (grid.LastStart() > 0) {
                const auto thumb = grid.Thumb(fence.firstGridRow);
                if (y >= thumb.top && y < thumb.bottom) {
                    fence.gridDragOffset = y - thumb.top;
                    SetCapture(window);
                } else {
                    fence.firstGridRow = std::clamp(fence.firstGridRow + (y < thumb.top ? -grid.page : grid.page), 0, grid.LastStart());
                    InvalidateRect(window, nullptr, FALSE);
                }
            }
            return 0;
        }
        int column = 0;
        while (column + 1 < grid.columns && x >= grid.Edge(column + 1)) ++column;
        const int index = (fence.firstGridRow + y / grid.height) * grid.columns + column;
        if (index >= grid.items) return std::nullopt;
        if (message == WM_LBUTTONDBLCLK) {
            if (!desktop::HostedOnDesktop(fence.window)) SetFocus(window);
            SendMessageW(window, LB_SETCURSEL, index, 0);
            InvalidateRect(window, nullptr, FALSE);
            // Posted while this call is a replay of a click the desktop host ate, the notice waits
            // behind it and the item never opens. Send it straight through.
            SendMessageW(fence.window, WM_COMMAND, MAKEWPARAM(listId, LBN_DBLCLK), reinterpret_cast<LPARAM>(window));
            return 0;
        }
        // A single click belongs to the selection handler, which also starts a drag.
        return std::nullopt;
    }
    case WM_RBUTTONUP: {
        const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const auto grid = MeasureGrid(fence);
        if (point.x < 0 || point.y < 0 || point.x >= grid.bounds.right || point.y >= grid.bounds.bottom) return 0;
        POINT screen = point;
        ClientToScreen(window, &screen);
        SendMessageW(fence.window, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(window), MAKELPARAM(screen.x, screen.y));
        return 0;
    }
    case WM_MOUSEMOVE:
        if (fence.gridDragOffset >= 0 && GetCapture() == window) {
            const auto grid = MeasureGrid(fence);
            const auto thumb = grid.Thumb(0);
            const int travel = std::max(1L, grid.bounds.bottom - (thumb.bottom - thumb.top));
            fence.firstGridRow = MulDiv(std::clamp(GET_Y_LPARAM(lParam) - fence.gridDragOffset, 0, travel),
                grid.LastStart(), travel);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_CAPTURECHANGED: fence.gridDragOffset = -1; break;
    case WM_LBUTTONUP:
        if (GetCapture() == window) ReleaseCapture();
        fence.gridDragOffset = -1;
        return 0;
    case WM_KEYDOWN: {
        const auto grid = MeasureGrid(fence);
        if (!grid.items) break;
        const int selected = static_cast<int>(SendMessageW(window, LB_GETCARETINDEX, 0, 0));
        int index = selected;
        switch (wParam) {
        case VK_LEFT: --index; break;
        case VK_RIGHT: ++index; break;
        case VK_UP: index -= grid.columns; break;
        case VK_DOWN: index += grid.columns; break;
        case VK_PRIOR: index -= grid.columns * grid.page; break;
        case VK_NEXT: index += grid.columns * grid.page; break;
        case VK_HOME: index = 0; break;
        case VK_END: index = grid.items - 1; break;
        case VK_RETURN:
            PostMessageW(fence.window, WM_COMMAND, MAKEWPARAM(listId, LBN_DBLCLK), reinterpret_cast<LPARAM>(window));
            return 0;
        default: return std::nullopt;
        }
        index = selected < 0 && wParam != VK_END ? 0 : std::clamp(index, 0, grid.items - 1);
        const WPARAM modifiers = ((GetKeyState(VK_CONTROL) & 0x8000) ? MK_CONTROL : 0) |
            ((GetKeyState(VK_SHIFT) & 0x8000) ? MK_SHIFT : 0);
        if ((modifiers & MK_CONTROL) && !(modifiers & MK_SHIFT)) SendMessageW(window,LB_SETCARETINDEX,index,FALSE);
        else selection::Choose(window,index,modifiers);
        const int row = index / grid.columns;
        fence.firstGridRow = std::clamp(fence.firstGridRow, std::max(0, row - grid.page + 1), row);
        InvalidateRect(window, nullptr, FALSE);
        PostMessageW(fence.window, WM_COMMAND, MAKEWPARAM(listId, LBN_SELCHANGE), reinterpret_cast<LPARAM>(window));
        return 0;
    }
    }
    return std::nullopt;
}

// An item dragged about inside its own fence changes its place instead of leaving. The fence
// asks the selection for the pointer and keeps the place it is over, so that both the list and
// the grid can show it.
std::optional<std::wstring> ReadItem(HWND list, LRESULT index);
void DropFenceItem(Fence& fence);
bool CanReorder(const Fence& fence) {
    return !TodoFence(fence) && fence.portalRoot.empty() && fence.appearance.sortBy == layout::SortBy::None;
}

// Where an item dropped with the pointer at (x,y), in list-client pixels, would go: in front of
// the item the pointer is on, or behind the last one when it is on that one's right half.
// The count itself means the end, and -1 that the pointer has left the list.
int ReorderRow(const Fence& fence, int x, int y) {
    RECT client{};
    GetClientRect(fence.list, &client);
    client.right -= ScaleForFence(fence, 10);
    if (x < 0 || x >= client.right || y < 0 || y >= client.bottom) return -1;
    const int count = static_cast<int>(SendMessageW(fence.list, LB_GETCOUNT, 0, 0));
    int at = 0;
    bool pastHalf = false;
    if (!GridView(fence)) {
        const int height = std::max(1, RowHeight(fence));
        at = std::min(y / height, std::max(0, count - 1));
        pastHalf = y % height >= height / 2;
    } else {
        const auto grid = MeasureGrid(fence);
        int column = 0;
        while (column + 1 < grid.columns && x >= grid.Edge(column + 1)) ++column;
        at = std::min((fence.firstGridRow + y / grid.height) * grid.columns + column, std::max(0, count - 1));
        // Right of the last column of a row is still that item: the next one is down a row.
        pastHalf = x >= grid.Edge(column) + (grid.Edge(column + 1) - grid.Edge(column)) / 2;
    }
    return pastHalf && at == count - 1 ? count : at;
}

// `index >= 0`: may this item, pulled to (x,y), stay in the fence? The drag is taken over only
// while the pointer is over another item of the same fence. -1 reports where the pointer is,
// and -2 means the move was given up.
bool MoveFenceItem(Fence& fence, int index, int x, int y) {
    if (!CanReorder(fence)) return false;
    if (index == -2) {
        if (fence.reorderOver >= 0) {
            fence.reorderFrom = fence.reorderOver = -1;
            InvalidateRect(fence.list, nullptr, FALSE);
        }
        return true;
    }
    const int over = ReorderRow(fence, x, y);
    if (index == -3) {
        // Released: the item goes where the pointer is, if that is a place in the fence.
        fence.reorderOver = over;
        DropFenceItem(fence);
        return true;
    }
    if (index < 0) {
        // Still inside: show the place under the pointer. Outside: the item is dragged out.
        if (over < 0) {
            if (fence.reorderOver >= 0) {
                fence.reorderFrom = fence.reorderOver = -1;
                InvalidateRect(fence.list, nullptr, FALSE);
            }
            return false;
        }
        if (over != fence.reorderOver) {
            fence.reorderOver = over;
            InvalidateRect(fence.list, nullptr, FALSE);
        }
        return true;
    }
    const int count = static_cast<int>(SendMessageW(fence.list, LB_GETCOUNT, 0, 0));
    // Only one item has a place of its own to change; several go together, and leave together.
    if (count < 2 || selection::Indices(fence.list).size() != 1) return false;
    // Outside the list on the first move: the item leaves the fence instead of changing place.
    if (over < 0) return false;
    fence.reorderFrom = index;
    fence.reorderOver = over;
    InvalidateRect(fence.list, nullptr, FALSE);
    return true;
}

// Puts the moved item at the place it was released over, and keeps the list's order as the
// fence's own.
void DropFenceItem(Fence& fence) {
    const int from = fence.reorderFrom, over = fence.reorderOver;
    fence.reorderFrom = fence.reorderOver = -1;
    if (from < 0 || over < 0) return;
    const int count = static_cast<int>(SendMessageW(fence.list, LB_GETCOUNT, 0, 0));
    if (from >= count || over > count || from == over) { InvalidateRect(fence.list, nullptr, FALSE); return; }
    std::vector<std::wstring> text;
    for (int index = 0; index < count; ++index) text.push_back(ReadItem(fence.list, index).value_or(L""));
    const auto moving = text[from];
    text.erase(text.begin() + from);
    // The item goes in front of the one the pointer was released over. With the item itself
    // taken out first, that one has moved up a place when it came after.
    const int target = over > from ? over - 1 : over;
    text.insert(text.begin() + target, moving);
    // The saved order is the items' reference numbers (see CaptureLayout), so they are given out
    // again in row order. Only their relative order matters; the fence's next number is moved
    // past them so a later arrival cannot sort between two of these.
    fence.nextReference = std::max(fence.nextReference, static_cast<std::size_t>(count));
    SendMessageW(fence.list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(fence.list, LB_RESETCONTENT, 0, 0);
    for (int index = 0; index < count; ++index) {
        SendMessageW(fence.list, LB_INSERTSTRING, index, reinterpret_cast<LPARAM>(text[index].c_str()));
        SendMessageW(fence.list, LB_SETITEMDATA, index, index);
    }
    SendMessageW(fence.list, LB_SETCURSEL, target, 0);
    SendMessageW(fence.list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(fence.list, nullptr, FALSE);
    SaveChanges(fence);
    UpdateSidePane(fence);
}

void DecodeMouseActivate(WPARAM wParam, LPARAM lParam, UINT& mouse, WPARAM& hit) {
    mouse = 0;
    hit = HTCLIENT;
    const auto mouseMessage = [](UINT word) {
        switch (word) {
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK:
        case WM_NCRBUTTONDOWN:
            return true;
        default:
            return false;
        }
    };
    const UINT words[]{static_cast<UINT>(LOWORD(lParam)), static_cast<UINT>(HIWORD(lParam))};
    for (const UINT word : words) {
        if (mouseMessage(word)) mouse = word;
        else if (word <= HTHELP) hit = word;
    }
    if (wParam <= HTHELP) hit = wParam;
}

void StartDesktopMove(Fence& fence, HWND window, WPARAM hit) {
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    fence.desktopSizeHit = hit;
    fence.sizingFrame = true;
    UpdateFade(fence);
    GetWindowRect(window, &fence.moveOrigin);
    fence.moveGrab = {cursor.x - fence.moveOrigin.left, cursor.y - fence.moveOrigin.top};
    fence.moveSnappedX = fence.moveSnappedY = false;
    fence.movingTitle = false;
    PreviewMerge(fence, nullptr);
    SetCapture(window);
}

void DragDesktopMove(Fence& fence, HWND window) {
    if (!fence.desktopSizeHit) return;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    RECT bounds = fence.moveOrigin;
    const LONG width = bounds.right - bounds.left;
    const LONG height = bounds.bottom - bounds.top;
    if (fence.desktopSizeHit == HTCAPTION) {
        bounds.left = cursor.x - fence.moveGrab.x;
        bounds.top = cursor.y - fence.moveGrab.y;
        bounds.right = bounds.left + width;
        bounds.bottom = bounds.top + height;
        fence.movingTitle = true;
    } else {
        if (fence.desktopSizeHit == HTLEFT || fence.desktopSizeHit == HTTOPLEFT ||
            fence.desktopSizeHit == HTBOTTOMLEFT) bounds.left = cursor.x;
        if (fence.desktopSizeHit == HTRIGHT || fence.desktopSizeHit == HTTOPRIGHT ||
            fence.desktopSizeHit == HTBOTTOMRIGHT) bounds.right = cursor.x;
        if (fence.desktopSizeHit == HTTOP || fence.desktopSizeHit == HTTOPLEFT ||
            fence.desktopSizeHit == HTTOPRIGHT) bounds.top = cursor.y;
        if (fence.desktopSizeHit == HTBOTTOM || fence.desktopSizeHit == HTBOTTOMLEFT ||
            fence.desktopSizeHit == HTBOTTOMRIGHT) bounds.bottom = cursor.y;
        const int minimumWidth = ScaleForFence(fence, 195);
        const int minimumHeight = Collapsed(fence) ? HeaderHeight(fence) : ScaleForFence(fence, 112);
        if (bounds.right - bounds.left < minimumWidth) {
            if (fence.desktopSizeHit == HTLEFT || fence.desktopSizeHit == HTTOPLEFT ||
                fence.desktopSizeHit == HTBOTTOMLEFT) bounds.left = bounds.right - minimumWidth;
            else bounds.right = bounds.left + minimumWidth;
        }
        if (bounds.bottom - bounds.top < minimumHeight) {
            if (fence.desktopSizeHit == HTTOP || fence.desktopSizeHit == HTTOPLEFT ||
                fence.desktopSizeHit == HTTOPRIGHT) bounds.top = bounds.bottom - minimumHeight;
            else bounds.bottom = bounds.top + minimumHeight;
        }
    }
    if (fence.desktopSizeHit == HTCAPTION && fence.app.snap && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
        const int threshold = std::max(8, MulDiv(12, GetDpiForWindow(window), 96));
        const int releaseX = fence.moveSnappedX ? threshold + 8 : threshold;
        const int releaseY = fence.moveSnappedY ? threshold + 8 : threshold;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &info)) {
            LONG bestX = 0, bestY = 0;
            int bestAbsX = releaseX + 1, bestAbsY = releaseY + 1;
            const auto consider = [&](LONG delta, LONG& best, int& bestAbs, int release) {
                const int magnitude = std::abs(static_cast<int>(delta));
                if (magnitude <= release && magnitude < bestAbs) { bestAbs = magnitude; best = delta; }
            };
            const auto considerRect = [&](const RECT& target) {
                consider(target.left - bounds.left, bestX, bestAbsX, releaseX);
                consider(target.right - bounds.right, bestX, bestAbsX, releaseX);
                consider(target.right - bounds.left, bestX, bestAbsX, releaseX);
                consider(target.left - bounds.right, bestX, bestAbsX, releaseX);
                consider(target.top - bounds.top, bestY, bestAbsY, releaseY);
                consider(target.bottom - bounds.bottom, bestY, bestAbsY, releaseY);
                consider(target.bottom - bounds.top, bestY, bestAbsY, releaseY);
                consider(target.top - bounds.bottom, bestY, bestAbsY, releaseY);
            };
            considerRect(info.rcWork);
            for (const auto& other : fence.app.fences) {
                RECT otherBounds{};
                if (other.get() != &fence && IsWindowVisible(other->window) &&
                    GetWindowRect(other->window, &otherBounds)) considerRect(otherBounds);
            }
            fence.moveSnappedX = bestAbsX <= releaseX;
            fence.moveSnappedY = bestAbsY <= releaseY;
            if (fence.moveSnappedX) { bounds.left += bestX; bounds.right += bestX; }
            if (fence.moveSnappedY) { bounds.top += bestY; bounds.bottom += bestY; }
        } else {
            fence.moveSnappedX = fence.moveSnappedY = false;
        }
    } else {
        fence.moveSnappedX = fence.moveSnappedY = false;
    }
    if (fence.desktopSizeHit == HTCAPTION) PreviewMerge(fence, MergeTargetAtCursor(fence));
    RECT previous{};
    const bool hadPrevious = GetWindowRect(window, &previous) != FALSE;
    PositionFence(fence, bounds, false);
    // The desktop icon view does not erase a child after it moves. Repaint the hole
    // left behind, or the previous fence stays painted on the wallpaper.
    if (hadPrevious && !EqualRect(&previous, &bounds))
        RepaintDesktopArea(GetParent(window), previous);
}

void FinishDesktopMove(Fence& fence, HWND window, bool cancel) {
    if (!fence.desktopSizeHit) return;
    fence.desktopSizeHit = 0;
    fence.sizingFrame = false;
    UpdateFade(fence);
    if (GetCapture() == window) ReleaseCapture();
    const bool movedByTitle = std::exchange(fence.movingTitle, false);
    PreviewMerge(fence, nullptr);
    RECT bounds{};
    if (cancel || !GetWindowRect(window, &bounds)) {
        PositionFence(fence, fence.preferredBounds);
        return;
    }
    if (movedByTitle && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) &&
        (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
        PositionFence(fence, fence.preferredBounds);
        return;
    }
    if (movedByTitle && !EqualRect(&bounds, &fence.moveOrigin) &&
        !(GetAsyncKeyState(VK_ESCAPE) & 0x8000)) {
        if (auto* target = MergeTargetAtCursor(fence)) {
            GroupWith(fence, *target);
            return;
        }
    }
    if (fence.rolledUp) {
        bounds.right = bounds.left + (fence.preferredBounds.right - fence.preferredBounds.left);
        bounds.bottom = bounds.top + (fence.preferredBounds.bottom - fence.preferredBounds.top);
    }
    const HMONITOR previous = FenceMonitor(fence);
    fence.preferredBounds = bounds;
    const HMONITOR current = FenceMonitor(fence);
    if (current != previous) {
        fence.desktopPage = ActivePage(fence.app, current);
        std::erase(fence.mirroredPages, fence.desktopPage);
    }
    SharePlacement(fence);
    PositionFence(fence, fence.preferredBounds);
    SaveChanges(fence);
    if (fence.useWallpaper) {
        UpdateBackdrop(fence);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
    }
    if (desktop::HostedOnDesktop(window) && movedByTitle) {
        RECT vacated = fence.moveOrigin;
        UnionRect(&vacated, &vacated, &bounds);
        RepaintDesktopArea(GetParent(window), vacated);
    }
    // The fence now covers a new part of the desktop. An icon under it has to step aside.
    ClearIconsFromFences(fence.app);
}

struct Fence* keyFence = nullptr;
HWND keyFenceWindow = nullptr;

// Keys go to the window in front, and a fence on the desktop is never that: it is a child of
// the desktop and is not activated by a click. So the click leaves a top-level window the
// size of a pixel in front instead, which hands the keys it gets to the fence. Delete and F2
// act on what the fence's list has selected. The window goes away as soon as it loses the
// focus, so nothing else is kept from taking the foreground.
LRESULT CALLBACK KeyRelay(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_KEYDOWN:
        // The fence owns the selection the keys act on, so it decides what they mean.
        if (keyFence && !keyFence->closing) SendMessageW(keyFence->window, WM_KEYDOWN, wParam, lParam);
        return 0;
    case WM_KILLFOCUS:
        // A relay left over from an earlier click is destroyed here as well. Only the live one
        // takes the fence with it.
        if (keyFenceWindow == window) {
            keyFence = nullptr;
            keyFenceWindow = nullptr;
        }
        DestroyWindow(window);
        return 0;
    case WM_NCDESTROY:
        keyFenceWindow = nullptr;
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

void TakeFenceKeys(Fence& fence) {
    static bool registered = false;
    static constexpr wchar_t className[] = L"DeskFences.KeyRelay";
    if (!registered) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = KeyRelay;
        windowClass.hInstance = fence.app.instance;
        windowClass.lpszClassName = className;
        registered = RegisterClassW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }
    if (!registered) return;
    // A second click moves the one relay instead of stacking up another.
    if (keyFenceWindow) DestroyWindow(keyFenceWindow);
    const HWND relay = CreateWindowExW(WS_EX_TOOLWINDOW, className, L"", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, fence.app.instance, nullptr);
    if (!relay) return;
    keyFence = &fence;
    keyFenceWindow = relay;
    ShowWindow(relay, SW_SHOWNOACTIVATE);
    SetForegroundWindow(relay);
    SetFocus(relay);
}

void PostClientClick(HWND window, UINT mouse) {
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    ScreenToClient(window, &cursor);
    const UINT deliver = mouse == WM_NCLBUTTONDOWN || mouse == WM_NCLBUTTONDBLCLK
        ? (mouse == WM_NCLBUTTONDBLCLK ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN) : mouse;
    const bool right = deliver == WM_RBUTTONDOWN || deliver == WM_RBUTTONDBLCLK;
    const WPARAM buttons = (right ? MK_RBUTTON : MK_LBUTTON) |
        ((GetKeyState(VK_CONTROL) & 0x8000) ? MK_CONTROL : 0) |
        ((GetKeyState(VK_SHIFT) & 0x8000) ? MK_SHIFT : 0);
    // Only the activating press is discarded. Its release still arrives. Posting that release
    // now would finish a drag before the pointer moves, and would open the item menu twice.
    PostMessageW(window, deliver, buttons, MAKELPARAM(cursor.x, cursor.y));
}

// The desktop host eats the activating press, so a double-click arrives as two separate downs
// and the list never sees WM_LBUTTONDBLCLK. Remember the last press and promote the second one.
bool PromoteDesktopDoubleClick(HWND window, UINT& mouse) {
    if (mouse != WM_LBUTTONDOWN && mouse != WM_LBUTTONDBLCLK) return false;
    struct Press { HWND window = nullptr; POINT at{}; ULONGLONG when = 0; };
    static Press last;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return false;
    const ULONGLONG now = GetTickCount64();
    const UINT dpi = GetDpiForWindow(window);
    const int limitX = GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi);
    const int limitY = GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi);
    const bool again = last.window == window && now - last.when <= GetDoubleClickTime() &&
        std::abs(cursor.x - last.at.x) <= limitX && std::abs(cursor.y - last.at.y) <= limitY;
    last = {window, cursor, now};
    if (!again || mouse == WM_LBUTTONDBLCLK) return false;
    mouse = WM_LBUTTONDBLCLK;
    return true;
}

LRESULT CALLBACK FadeChild(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                           UINT_PTR identifier, DWORD_PTR context) {
    auto& fence = *reinterpret_cast<Fence*>(context);
    if (desktop::HostedOnDesktop(fence.window)) {
        if (message == WM_MOUSEACTIVATE) {
            // Eating the click keeps Explorer from starting a desktop selection on top of the fence.
            // The click is posted back so the list still selects, opens, and scrolls.
            UINT mouse = 0;
            WPARAM hit = HTCLIENT;
            DecodeMouseActivate(wParam, lParam, mouse, hit);
            PromoteDesktopDoubleClick(window, mouse);
            if (mouse == WM_LBUTTONDOWN) TakeFenceKeys(fence);
            if (mouse) PostClientClick(window, mouse);
            return MA_NOACTIVATEANDEAT;
        }
        if (message == WM_SETFOCUS && fence.app.tray)
            PostMessageW(fence.app.tray, desktopSync, 0, 0);
    }
    if (message == WM_MOUSEMOVE) FadeMouseMove(fence, window, false);
    if (message == WM_MOUSELEAVE) FadeMouseLeave(fence, window, false);
    if (window == fence.more || window == fence.addButton) {
        if (message == WM_ERASEBKGND) return TRUE;
        if (message == WM_PAINT) {
            PAINTSTRUCT paint{};
            BeginPaint(window, &paint);
            EndPaint(window, &paint);
            return 0;
        }
        if (message == WM_PRINTCLIENT) return 0;
    }
    if (window == fence.list && (message == WM_PAINT || message == WM_SIZE) &&
        (GetWindowLongPtrW(window,GWL_STYLE) & WS_VSCROLL)) ShowScrollBar(window,SB_VERT,FALSE);
    if (window == fence.list && !GridView(fence) && message == WM_ERASEBKGND &&
        fence.rollupAnimating) return TRUE;
    if (window == fence.list && GridView(fence)) {
        if (const auto result = GridMessage(fence, message, wParam, lParam)) return *result;
    }
    if (window == fence.list && !GridView(fence) &&
        (message == WM_PAINT || message == WM_LBUTTONDOWN || message == WM_MOUSEMOVE ||
         message == WM_LBUTTONUP || message == WM_CAPTURECHANGED)) {
        const auto grid=MeasureGrid(fence);
        const int top=static_cast<int>(SendMessageW(window,LB_GETTOPINDEX,0,0));
        const int page=std::max(1,static_cast<int>(grid.bounds.bottom)/RowHeight(fence));
        const int last=std::max(0,grid.items-page);
        const LONG length=grid.items > 0 ? std::min(grid.bounds.bottom,
            std::max<LONG>(20,grid.bounds.bottom*page/grid.items)) : 0;
        const int travel=std::max<LONG>(1,grid.bounds.bottom-length);
        const LONG position=last > 0 ? MulDiv(travel,std::min(top,last),last) : 0;
        if (message == WM_LBUTTONDOWN && last > 0 && GET_X_LPARAM(lParam) >= grid.bounds.right-grid.rail) {
            const int y=GET_Y_LPARAM(lParam);
            if(y >= position && y < position+length) {
                fence.gridDragOffset=y-position;
                SetCapture(window);
            } else {
                SendMessageW(window,LB_SETTOPINDEX,std::clamp(top+(y < position ? -page : page),0,last),0);
                InvalidateRect(window,nullptr,FALSE);
            }
            return 0;
        }
        if(message == WM_MOUSEMOVE && fence.gridDragOffset >= 0 && GetCapture() == window) {
            const int value=MulDiv(std::clamp(GET_Y_LPARAM(lParam)-fence.gridDragOffset,0,travel),last,travel);
            SendMessageW(window,LB_SETTOPINDEX,value,0);
            InvalidateRect(window,nullptr,FALSE);
            return 0;
        }
        if(message == WM_LBUTTONUP && GetCapture() == window && fence.gridDragOffset >= 0) {
            fence.gridDragOffset=-1;
            ReleaseCapture();
            return 0;
        }
        if(message == WM_CAPTURECHANGED) fence.gridDragOffset=-1;
        if(message == WM_PAINT) {
            const auto result=DefSubclassProc(window,message,wParam,lParam);
            if (!grid.items) {
                const auto dc=GetDC(window);
                DrawEmptyState(fence,dc,grid.bounds);
                ReleaseDC(window,dc);
            }
            if(last > 0 && (fence.hovered || fence.menuOpen)) {
                const HDC dc=GetDC(window);
                PaintFill(dc,{grid.bounds.right-grid.rail+2,position,grid.bounds.right-2,position+length},BlendColor(fence.bodyColor,fence.backgroundText,36));
                ReleaseDC(window,dc);
            }
            return result;
        }
    }
    if (window == fence.tabs) {
        if (message == WM_ERASEBKGND) return TRUE;
        if (message == WM_PAINT) {
            PAINTSTRUCT paint{};
            const HDC dc = BeginPaint(window, &paint);
            PaintFenceTabs(fence, dc);
            EndPaint(window, &paint);
            return 0;
        }
        if (message == WM_PRINTCLIENT) {
            PaintFenceTabs(fence, reinterpret_cast<HDC>(wParam));
            return 0;
        }
    }
    if (message == WM_ERASEBKGND && window == fence.list && !fence.frosted.pixels.empty()) {
        RECT rect{};
        GetClientRect(window, &rect);
        PaintSurface(fence, reinterpret_cast<HDC>(wParam), window, rect, fence.bodyColor);
        return TRUE;
    }
    if (message == WM_NCDESTROY) {
        if (fence.fade.tracked == window) fence.fade.tracked = nullptr;
        RemoveWindowSubclass(window, FadeChild, identifier);
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

void DragFenceItems(Fence& fence);
void RemoveFenceItem(Fence& fence, const std::wstring& path);
void RenameFenceItem(Fence& fence);
void DeleteFenceItems(Fence& fence);
bool MoveFenceItem(Fence& fence, int index, int x, int y);

void TrackFadeChild(Fence& fence, HWND window) {
    if (!window) return;
    SetWindowSubclass(window, FadeChild, 1, reinterpret_cast<DWORD_PTR>(&fence));
    if (window == fence.list) selection::Install(window,{
        [&fence](int index) {
            RECT rect{};
            SendMessageW(fence.list,LB_GETITEMRECT,index,reinterpret_cast<LPARAM>(&rect));
            if (GridView(fence)) InflateRect(&rect,-ScaleForFence(fence,6),-ScaleForFence(fence,4));
            else {
                rect.left += ScaleForFence(fence,4);
                RECT client{};
                GetClientRect(fence.list,&client);
                rect.right = client.right-ScaleForFence(fence,14);
            }
            return rect;
        },
        [&fence] {
            RECT rect{};
            GetClientRect(fence.list,&rect);
            rect.right = std::max(0L,rect.right-ScaleForFence(fence,10));
            return rect;
        },
        [&fence] {
            return (GridView(fence) ? fence.firstGridRow :
                static_cast<int>(SendMessageW(fence.list,LB_GETTOPINDEX,0,0))) * RowHeight(fence);
        },
        [&fence](int direction) {
            SendMessageW(fence.list,WM_VSCROLL,direction < 0 ? SB_LINEUP : SB_LINEDOWN,0);
        },
        [&fence] { DragFenceItems(fence); },
        [&fence](int index, int x, int y) { return MoveFenceItem(fence, index, x, y); }});
}

bool ApplyFenceAppearance(Fence& fence, const layout::Appearance& style) {
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof(contrast);
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    const bool highContrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    const COLORREF border = highContrast ? 0xFFFFFFFF : 0xFFFFFFFE;
    DwmSetWindowAttribute(fence.window, DWMWA_BORDER_COLOR, &border, sizeof(border));
    const bool custom = style.background != layout::systemFenceColor;
    const bool canUseBackdrop = !highContrast && !custom && !style.fadeWhenIdle &&
        style.opacity == layout::maximumOpacity && style.material == layout::Material::Mica;
    if (!appearance::ApplyOpacity(fence.window, style.opacity)) return false;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(fence.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    auto backdrop = canUseBackdrop ? DWMSBT_MAINWINDOW : DWMSBT_NONE;
    const MARGINS glassMargins{-1, -1, -1, -1};
    const MARGINS solidMargins{};
    const auto result = DwmSetWindowAttribute(fence.window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    const bool glass = canUseBackdrop && SUCCEEDED(result) &&
        SUCCEEDED(DwmExtendFrameIntoClientArea(fence.window, &glassMargins));
    if (!glass) {
        backdrop = DWMSBT_NONE;
        DwmSetWindowAttribute(fence.window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
        DwmExtendFrameIntoClientArea(fence.window, &solidMargins);
    }
    const COLORREF body = highContrast ? GetSysColor(COLOR_WINDOW) :
        custom ? style.background : glass ? RGB(0, 0, 0) : RGB(34, 41, 54);
    const COLORREF heading = highContrast ? body : style.headerBackground != layout::systemFenceColor
        ? style.headerBackground : body;
    HBRUSH brush = CreateSolidBrush(body);
    if (!brush) return false;
    if (fence.backgroundBrush) DeleteObject(fence.backgroundBrush);
    fence.backgroundBrush = brush;
    fence.bodyColor = body;
    fence.headerColor = heading;
    fence.headerHoverColor = highContrast || style.headerHoverBackground == layout::systemFenceColor
        ? heading : style.headerHoverBackground;
    fence.backgroundText = highContrast ? GetSysColor(COLOR_WINDOWTEXT) : appearance::TextColor(body);
    fence.headerText = highContrast ? fence.backgroundText : appearance::TextColor(heading);
    StopFade(fence);
    CancelFadeTracking(fence);
    fence.appearance = style;
    fence.useWallpaper = !highContrast && style.material == layout::Material::Acrylic;
    UpdateBackdrop(fence, true);
    if (!style.expandOnHover) fence.hoverExpanded = false;
    if (!fence.hovered && !fence.menuOpen && fence.headerShade) {
        StopHeaderShade(fence);
        fence.headerShade = 0;
    }
    UpdateFenceFonts(fence);
    if (fence.todoPluginView && fence.todoPlugin && fence.todoPlugin->theme) {
        DeskFencesTodoHost host{};
        host.api = deskFencesTodoApi;
        host.fence = fence.window;
        host.parent = fence.window;
        host.body = fence.bodyColor;
        host.ink = fence.backgroundText;
        host.accent = fence.headerText;
        host.font = fence.bodyFont;
        host.dpi = GetDpiForWindow(fence.window);
        host.dialog = [](void*, HINSTANCE instance, const DLGTEMPLATE* resource,
                         HWND owner, DLGPROC procedure, LPARAM data) {
            return ui::ShowDialogTemplate(instance, resource, owner, procedure, data);
        };
        fence.todoPlugin->theme(fence.todoPluginView, &host);
    }
    fence.fade.current = fence.fade.target = style.opacity;
    TrackFadeChild(fence, fence.list);
    TrackFadeChild(fence, fence.tabs);
    TrackFadeChild(fence, fence.more);
    TrackFadeChild(fence, fence.addButton);
    UpdateRowHeight(fence);
    if (Collapsed(fence)) RefreshRollup(fence);
    else ResizeFenceChildren(fence);
    if (!Collapsed(fence) && !fence.appearance.hideItems) EnsureTodoView(fence);
    UpdateTitle(fence);
    RedrawWindow(fence.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    UpdateFade(fence);
    return true;
}

void UpdatePortalTitle(Fence& fence, const wchar_t* detail = L"") {
    fence.status = detail;
    UpdateTitle(fence);
}

void LoadPortal(Fence& fence, const std::filesystem::path& folder,
                Navigation navigation = Navigation::Visit) {
    if (fence.job) {
        return;
    }
    fence.job = portal::Start(folder);
    if (fence.job && SetTimer(fence.window, portalTimer, 125, nullptr)) {
        fence.pendingNavigation = navigation;
        UpdatePortalTitle(fence, L" · 正在读取");
        return;
    }
    fence.job.reset();
    UpdatePortalTitle(fence, L" · 暂时无法读取，请刷新重试");
}

void UpdatePortalMenu(const Fence& fence) {
    const HMENU menu = fence.actions;
    EnableMenuItem(menu, upId, MF_BYCOMMAND |
        (fence.listing.folder == fence.portalRoot ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(menu, backId, MF_BYCOMMAND |
        (fence.historyIndex == 0 ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(menu, forwardId, MF_BYCOMMAND |
        (fence.historyIndex + 1 >= fence.history.size() ? MF_GRAYED : MF_ENABLED));
}

void RecordNavigation(Fence& fence, const std::filesystem::path& folder) {
    switch (fence.pendingNavigation) {
    case Navigation::Back:
        --fence.historyIndex;
        break;
    case Navigation::Forward:
        ++fence.historyIndex;
        break;
    case Navigation::Visit:
    case Navigation::Refresh:
    case Navigation::Resume:
        if (fence.history.empty() || fence.history[fence.historyIndex] != folder) {
            if (!fence.history.empty()) {
                fence.history.resize(fence.historyIndex + 1);
            }
            constexpr std::size_t maxHistory = 64;
            if (fence.history.size() == maxHistory) {
                fence.history.erase(fence.history.begin());
            }
            fence.history.push_back(folder);
            fence.historyIndex = fence.history.size() - 1;
        }
        break;
    }
}

void FinishPortal(Fence& fence) {
    if (!fence.job || !fence.job->ready.load(std::memory_order_acquire)) {
        return;
    }
    KillTimer(fence.window, portalTimer);
    auto job = std::move(fence.job);
    if (job->listing.error) {
        UpdatePortalTitle(fence, L" · 读取失败，请检查目录后重试");
        if (fence.directoryDirty) {
            SetTimer(fence.window, changeTimer, 200, nullptr);
        }
        return;
    }

    std::optional<std::wstring> selectedName;
    LRESULT scroll = 0;
    if (job->listing.folder == fence.listing.folder) {
        const auto index = SendMessageW(fence.list, LB_GETCURSEL, 0, 0);
        if (const auto* entry = PortalEntry(fence, index)) selectedName = entry->name;
        scroll = SendMessageW(fence.list, LB_GETTOPINDEX, 0, 0);
    }
    RecordNavigation(fence, job->listing.folder);
    fence.listing = std::move(job->listing);
    const bool resumed = fence.pendingNavigation == Navigation::Resume && scroll == 0;
    if (resumed) scroll = fence.resumeScroll;
    fence.itemInfo.clear();
    fence.panePath.clear();
    if (fence.dropFolder) {
        *fence.dropFolder = fence.listing.folder;
    }
    fence.directoryDirty = false;
    KillTimer(fence.window, changeTimer);
    fence.watcher = portal::Subscribe(std::move(job->notification), fence.window,
                                      folderChanged, fence.app.nextWatchToken++);
    SendMessageW(fence.list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(fence.list, LB_RESETCONTENT, 0, 0);
    LRESULT newSelection = LB_ERR;
    for (std::size_t key = 0; key < fence.listing.entries.size(); ++key) {
        const auto& entry = fence.listing.entries[key];
        const std::wstring label = entry.directory ? L"[目录] " + entry.name : entry.name;
        const auto index = SendMessageW(fence.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (index < 0) {
            fence.listing.limited = true;
            break;
        }
        SendMessageW(fence.list, LB_SETITEMDATA, index, key);
        if (selectedName && entry.name == *selectedName) {
            newSelection = index;
        }
    }
    if (newSelection != LB_ERR) {
        SendMessageW(fence.list, LB_SETCURSEL, newSelection, 0);
    }
    if (scroll > 0) {
        const auto count = SendMessageW(fence.list, LB_GETCOUNT, 0, 0);
        if (count > 0) {
            SendMessageW(fence.list, LB_SETTOPINDEX, std::min(scroll, count - 1), 0);
        }
    }
    SendMessageW(fence.list, WM_SETREDRAW, TRUE, 0);
    if (fence.appearance.sortBy != layout::SortBy::None) SortFence(fence);
    if (resumed && GridView(fence)) {
        fence.firstGridRow = std::clamp(static_cast<int>(fence.resumeScroll), 0, MeasureGrid(fence).LastStart());
        InvalidateRect(fence.list, nullptr, FALSE);
    }
    InvalidateRect(fence.list, nullptr, TRUE);
    UpdateSidePane(fence);
    UpdatePortalTitle(fence, fence.listing.limited ? L" · 列表已截断" :
                      (fence.watcher ? L"" : L" · 自动刷新不可用"));
    UpdatePortalMenu(fence);
    if (Collapsed(fence)) WarmItemIcons(fence);
}

std::optional<std::wstring> ReadItem(HWND list, LRESULT index) {
    const auto length = SendMessageW(list, LB_GETTEXTLEN, index, 0);
    if (length == LB_ERR) {
        return std::nullopt;
    }
    std::wstring path(static_cast<size_t>(length) + 1, L'\0');
    if (SendMessageW(list, LB_GETTEXT, index, reinterpret_cast<LPARAM>(path.data())) == LB_ERR) {
        return std::nullopt;
    }
    path.resize(length);
    return path;
}

HWND CreateItemView(Fence& fence) {
    return CreateWindowExW(0, L"LISTBOX", nullptr,
        WS_CHILD | (GridView(fence) ? 0 : WS_VSCROLL) | WS_TABSTOP | LBS_NOTIFY |
        (TodoFence(fence) ? 0 : LBS_EXTENDEDSEL) | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
        0, 0, 0, 0, fence.window, reinterpret_cast<HMENU>(listId), nullptr, nullptr);
}

void LoadTodoPlugin(Fence& fence) {
    if (!TodoFence(fence) || fence.todoPlugin || !plugins::TodoPluginAvailable(fence.app.layoutFile)) return;
    const auto path = plugins::TodoModulePath(fence.app.layoutFile);
    const auto module = LoadLibraryW(path.c_str());
    if (!module) return;
    using Load = const DeskFencesTodoPlugin* (*)();
    const auto raw = GetProcAddress(module, "DeskFencesTodoLoad");
    Load load = nullptr;
    if (raw) std::memcpy(&load, &raw, sizeof(load));
    const auto plugin = load ? load() : nullptr;
    if (!plugin || plugin->api != deskFencesTodoApi || !plugin->create) {
        FreeLibrary(module);
        return;
    }
    fence.todoPluginModule = module;
    fence.todoPlugin = plugin;
}

const Fence::ItemInfo& ReadItemInfo(Fence& fence, const std::wstring& path) {
    if (const auto previous = fence.itemInfo.find(path); previous != fence.itemInfo.end()) return previous->second;
    if (fence.itemInfo.size() >= 256) fence.itemInfo.clear();
    const auto extension = std::filesystem::path(path).extension().native();
    Fence::ItemInfo info{extension.empty() ? L"项目" : extension.substr(1) + L" 文件", {}, {}};
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!path.starts_with(L"\\\\") && GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            info.type = L"文件夹";
        } else {
            const auto size = (std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            info.size = size < 1024 ? std::to_wstring(size) + L" B" : size < 1024 * 1024
                ? std::to_wstring(size / 1024) + L" KB" : std::to_wstring(size / (1024 * 1024)) + L" MB";
        }
        FILETIME local{};
        SYSTEMTIME time{};
        std::array<wchar_t, 64> stamp{};
        if (FileTimeToLocalFileTime(&data.ftLastWriteTime, &local) && FileTimeToSystemTime(&local, &time) &&
            GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &time, nullptr, stamp.data(), stamp.size(), nullptr))
            info.modified = stamp.data();
    }
    return fence.itemInfo.emplace(path, std::move(info)).first->second;
}

void UpdateSidePane(Fence& fence) {
    const auto& style = fence.appearance;
    if (!style.detailsPane && !style.previewPane) return;
    const auto item = SendMessageW(fence.list, LB_GETCURSEL, 0, 0);
    std::wstring path;
    if (item >= 0) {
        if (fence.portalRoot.empty()) path = ReadItem(fence.list, item).value_or(L"");
        else if (const auto* entry = PortalEntry(fence, item)) path = (fence.listing.folder / entry->name).native();
    }
    fence.paneInfo.clear();
    if (!path.empty() && style.detailsPane) {
        const auto& info = ReadItemInfo(fence, path);
        fence.paneInfo = info.type;
        if (!info.size.empty()) fence.paneInfo += L"\n大小  " + info.size;
        if (!info.modified.empty()) fence.paneInfo += L"\n修改日期  " + info.modified;
        fence.paneInfo += L"\n\n" + path;
    }
    if (path != fence.panePath) {
        fence.paneImage.reset();
        fence.panePreview.clear();
        if (style.previewPane && !path.empty()) {
            fence.panePreview = L"此项目暂无内容预览。";
            auto extension = std::filesystem::path(path).extension().native();
            if (!extension.empty()) CharLowerBuffW(extension.data(), extension.size());
            const auto local = !path.starts_with(L"\\\\");
            const bool picture = extension == L".png" || extension == L".jpg" || extension == L".jpeg" || extension == L".bmp";
            const bool text = extension == L".txt" || extension == L".md" || extension == L".csv" || extension == L".log";
            if (local && picture) {
                std::error_code error;
                const auto size = std::filesystem::file_size(path, error);
                if (!error && size <= 8u * 1024 * 1024) fence.paneImage = wallpaper::Decode(path, fence.bodyColor);
            } else if (local && text) {
                std::ifstream input(std::filesystem::path(path), std::ios::binary);
                std::string sample(8192, '\0');
                input.read(sample.data(), static_cast<std::streamsize>(sample.size()));
                sample.resize(static_cast<std::size_t>(input.gcount()));
                if (sample.starts_with("\xef\xbb\xbf")) sample.erase(0, 3);
                const int count = sample.empty() ? 0 : MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                    sample.data(), static_cast<int>(sample.size()), nullptr, 0);
                if (count > 0) {
                    fence.panePreview.resize(count);
                    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, sample.data(), static_cast<int>(sample.size()),
                        fence.panePreview.data(), count);
                }
            }
        }
        fence.panePath = std::move(path);
    }
    InvalidateRect(fence.window, &fence.sidePane, FALSE);
}

void DrawSidePane(const Fence& fence, HDC dc) {
    auto area = fence.sidePane;
    if (IsRectEmpty(&area)) return;
    PaintFill(dc, area, BlendColor(fence.bodyColor, fence.backgroundText, 8));
    const auto saved = SaveDC(dc);
    if (fence.bodyFont) SelectObject(dc, fence.bodyFont);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fence.backgroundText);
    InflateRect(&area, -ScaleForFence(fence, 9), -ScaleForFence(fence, 8));
    IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
    RECT label = area;
    label.bottom = label.top + ScaleForFence(fence, 24);
    const auto& style = fence.appearance;
    DrawTextW(dc, fence.panePath.empty() ? L"请选择一个项目" :
        style.previewPane ? L"预览" : L"详细信息", -1, &label, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    area.top = label.bottom;
    if (!fence.panePath.empty()) {
        if (style.previewPane) {
            RECT preview = area;
            if (style.detailsPane) preview.bottom = preview.top + (area.bottom - area.top) * 3 / 5;
            if (fence.paneImage) {
                const auto& image = *fence.paneImage;
                const auto fit = wallpaper::FitPreview(preview, image);
                BITMAPINFO bitmap{};
                bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
                bitmap.bmiHeader.biWidth = image.width;
                bitmap.bmiHeader.biHeight = -image.height;
                bitmap.bmiHeader.biPlanes = 1;
                bitmap.bmiHeader.biBitCount = 32;
                StretchDIBits(dc, fit.left, fit.top, fit.right - fit.left, fit.bottom - fit.top,
                    0, 0, image.width, image.height, image.pixels.data(), &bitmap, DIB_RGB_COLORS, SRCCOPY);
            } else {
                DrawTextW(dc, fence.panePreview.c_str(), -1, &preview, DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
            }
            area.top = preview.bottom + ScaleForFence(fence, 6);
        }
        if (style.detailsPane) DrawTextW(dc, fence.paneInfo.c_str(), -1, &area, DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    }
    RestoreDC(dc, saved);
}

void SortFence(Fence& fence) {
    struct Row {
        std::wstring text;
        std::wstring key;
        LRESULT order;
        std::uint64_t value = 0;
        bool selected = false;
    };
    const auto count = SendMessageW(fence.list, LB_GETCOUNT, 0, 0);
    if (count < 2) return;
    const auto sort = fence.appearance.sortBy;
    const auto ascending = !fence.appearance.sortDescending;
    const auto active = SendMessageW(fence.list, LB_GETCURSEL, 0, 0);
    const auto caretOrder = active == LB_ERR ? LB_ERR : SendMessageW(fence.list, LB_GETITEMDATA, active, 0);
    const auto anchor = SendMessageW(fence.list,LB_GETANCHORINDEX,0,0);
    const auto anchorOrder = anchor == LB_ERR ? LB_ERR : SendMessageW(fence.list,LB_GETITEMDATA,anchor,0);
    const auto top = SendMessageW(fence.list, LB_GETTOPINDEX, 0, 0);
    std::vector<Row> rows;
    rows.reserve(count);
    for (LRESULT index = 0; index < count; ++index) {
        auto text = ReadItem(fence.list, index);
        if (!text) return;
        const auto order = SendMessageW(fence.list, LB_GETITEMDATA, index, 0);
        Row row{std::move(*text), {}, order};
        row.selected = SendMessageW(fence.list,LB_GETSEL,index,0) > 0;
        if (sort != layout::SortBy::None && sort != layout::SortBy::Added) {
            const auto* entry = fence.portalRoot.empty() ? nullptr : PortalEntry(fence, index);
            const auto path = entry ? (fence.listing.folder / entry->name).native() : row.text;
            const auto name = entry ? std::wstring_view(entry->name) : plugins::SearchName(path);
            if (sort == layout::SortBy::Name) {
                row.key = name;
            } else if (sort == layout::SortBy::Type) {
                const auto suffix = name.find_last_of(L'.');
                if (suffix != name.npos) row.key = name.substr(suffix + 1);
            } else if (sort == layout::SortBy::Opened) {
                const auto hit = fence.opened.find(path);
                if (hit != fence.opened.end()) row.value = hit->second;
            } else if (!path.starts_with(L"\\\\")) {
                WIN32_FILE_ATTRIBUTE_DATA info{};
                if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
                    const auto time = sort == layout::SortBy::Created ? info.ftCreationTime : info.ftLastWriteTime;
                    row.value = sort == layout::SortBy::Size
                        ? (std::uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow
                        : (std::uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime;
                }
            }
        }
        rows.push_back(std::move(row));
    }
    const auto less = [sort, ascending](const Row& left, const Row& right) {
        if (sort == layout::SortBy::None) return left.order < right.order;
        if (sort == layout::SortBy::Added) return ascending ? left.order < right.order : left.order > right.order;
        if (left.value != right.value) return ascending ? left.value < right.value : left.value > right.value;
        const auto order = CompareStringOrdinal(left.key.c_str(), -1, right.key.c_str(), -1, TRUE);
        return order == CSTR_EQUAL ? left.order < right.order : order == (ascending ? CSTR_LESS_THAN : CSTR_GREATER_THAN);
    };
    if (std::is_sorted(rows.begin(), rows.end(), less)) return;
    std::sort(rows.begin(), rows.end(), less);
    SendMessageW(fence.list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(fence.list, LB_RESETCONTENT, 0, 0);
    for (const auto& row : rows) {
        const auto index = SendMessageW(fence.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.text.c_str()));
        if (index < 0) break;
        SendMessageW(fence.list, LB_SETITEMDATA, index, row.order);
        if (row.selected) SendMessageW(fence.list,LB_SETSEL,TRUE,index);
        if (caretOrder == row.order) SendMessageW(fence.list,LB_SETCARETINDEX,index,FALSE);
        if (anchorOrder == row.order) SendMessageW(fence.list,LB_SETANCHORINDEX,index,0);
    }
    SendMessageW(fence.list, LB_SETTOPINDEX, top, 0);
    SendMessageW(fence.list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(fence.list, nullptr, TRUE);
}

bool WantsImageThumbnail(const Fence& fence, std::wstring_view path, bool directory) {
    if (!fence.appearance.imageThumbnails || directory || path.empty()) return false;
    const auto extension = std::filesystem::path(path).extension().native();
    static constexpr std::wstring_view kinds[]{
        L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".webp", L".tif", L".tiff", L".ico"};
    for (const auto kind : kinds) {
        if (CompareStringOrdinal(extension.c_str(), -1, kind.data(), static_cast<int>(kind.size()), TRUE) == CSTR_EQUAL)
            return true;
    }
    return false;
}

void DrawFenceItem(Fence& fence, const DRAWITEMSTRUCT& source, bool backgroundPainted) {
    auto item = source;
    RECT client{};
    GetClientRect(fence.list,&client);
    item.rcItem.right = std::min(item.rcItem.right,std::max(0L,client.right-ScaleForFence(fence,10)));
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    COLORREF text = selected ? GetSysColor(COLOR_HIGHLIGHTTEXT)
        : (fence.backgroundBrush ? fence.backgroundText : GetSysColor(COLOR_WINDOWTEXT));
    const HBRUSH brush = fence.backgroundBrush ? fence.backgroundBrush : GetSysColorBrush(COLOR_WINDOW);
    if (!backgroundPainted) {
        if (fence.frosted.pixels.empty()) FillRect(item.hDC, &item.rcItem, brush);
        else PaintSurface(fence, item.hDC, fence.list, item.rcItem, fence.bodyColor);
    }
    if (item.itemID == static_cast<UINT>(-1)) return;
    const auto label = ReadItem(fence.list, item.itemID);
    if (!label) return;

    icons::Request request{*label, IconPixels(fence), fence.appearance.iconTint, false};
    std::wstring fullPortalPath;
    std::wstring_view name = fence.appearance.fullPath ? std::wstring_view(*label) : plugins::SearchName(*label);
    if (!fence.portalRoot.empty()) {
        const auto* entry = PortalEntry(fence, item.itemID);
        if (!entry) return;
        request.path = (fence.listing.folder / entry->name).native();
        request.directory = entry->directory;
        name = entry->name;
        if (fence.appearance.fullPath) {
            fullPortalPath = request.path;
            name = fullPortalPath;
        }
    }
    const bool desktopItem = fence.desktopItems.contains(request.path);
    const bool reference = !desktopItem && fence.portalRoot.empty() &&
        (fence.managedFolder.empty() || std::filesystem::path(request.path).parent_path() != fence.managedFolder);
    const auto& itemStyle = desktopItem ? fence.appearance.desktopStyle :
        reference ? fence.appearance.referenceStyle : fence.appearance.managedStyle;
    if (!selected && itemStyle.color != layout::systemFenceColor) text = itemStyle.color;
    if (itemStyle.iconTint != layout::systemFenceColor) request.tint = itemStyle.iconTint;
    if (selected) {
        RECT highlight = item.rcItem;
        InflateRect(&highlight, -1, -1);
        FillRect(item.hDC, &highlight, GetSysColorBrush(COLOR_HIGHLIGHT));
    }
    HICON icon = nullptr;
    const auto mode = fence.appearance.itemView;
    const bool moreInfo = mode != layout::ItemView::List && !fence.appearance.iconGrid;
    const auto* info = moreInfo || fence.appearance.hideExtensions ? &ReadItemInfo(fence, request.path) : nullptr;
    if (fence.appearance.hideExtensions && !fence.appearance.fullPath && info && info->type != L"文件夹") {
        const auto dot = name.find_last_of(L'.');
        if (dot != name.npos && dot > 0) name = name.substr(0, dot);
    }
    if (!fence.appearance.iconGrid && fence.appearance.compactItems &&
        (mode == layout::ItemView::List || mode == layout::ItemView::Details))
        request.pixels = std::min(request.pixels, ScaleForFence(fence, 18));
    request.thumbnail = WantsImageThumbnail(fence, request.path, request.directory);
    const int pixels = request.pixels;
    icon = fence.app.iconCache.GetBlocking(std::move(request));
    if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
    const int inset = ScaleForFence(fence, 8);
    const bool grid = fence.appearance.iconGrid;
    const int x = grid ? (item.rcItem.left + item.rcItem.right - pixels) / 2 : item.rcItem.left + inset;
    const int y = item.rcItem.top + (grid ? inset : (item.rcItem.bottom - item.rcItem.top - pixels) / 2);
    DrawIconEx(item.hDC, x, y, icon, pixels, pixels, 0, nullptr, DI_NORMAL);

    const int saved = SaveDC(item.hDC);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, text);
    const HFONT font = desktopItem ? fence.desktopFont : reference ? fence.referenceFont : fence.managedFont;
    if (font) SelectObject(item.hDC,font);
    RECT textRect = item.rcItem;
    textRect.left = grid ? textRect.left + inset / 2 : x + pixels + inset;
    textRect.right -= inset;
    if (grid) {
        textRect.top = y + pixels + ScaleForFence(fence, 4);
        textRect.bottom -= ScaleForFence(fence, 4);
    }
    if (info && moreInfo && mode == layout::ItemView::Details && item.rcItem.right > ScaleForFence(fence, 220)) {
        textRect.right = item.rcItem.right * 53 / 100;
        RECT type{textRect.right + inset, textRect.top, item.rcItem.right * 78 / 100, textRect.bottom};
        RECT size{type.right + inset, textRect.top, item.rcItem.right - inset, textRect.bottom};
        DrawTextW(item.hDC, info->type.c_str(), -1, &type, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        DrawTextW(item.hDC, info->size.c_str(), -1, &size, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    } else if (info && moreInfo && (mode == layout::ItemView::Tiles || mode == layout::ItemView::Content)) {
        textRect.bottom = (textRect.top + textRect.bottom) / 2;
        RECT subtitle{textRect.left, textRect.bottom, textRect.right, item.rcItem.bottom - 2};
        auto summary = info->type;
        if (!info->size.empty()) summary += L"  ·  " + info->size;
        if (mode == layout::ItemView::Content && !info->modified.empty()) summary += L"  ·  " + info->modified;
        SetTextColor(item.hDC, selected ? text : BlendColor(text, fence.bodyColor, 20));
        DrawTextW(item.hDC, summary.c_str(), -1, &subtitle, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SetTextColor(item.hDC, text);
    }
    DrawTextW(item.hDC, name.data(), static_cast<int>(name.size()), &textRect,
              (grid ? DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL : DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS) |
              DT_NOPREFIX);
    if (saved) RestoreDC(item.hDC, saved);
    if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &item.rcItem);
}

void WarmItemIcons(Fence& fence) {
    if (TodoFence(fence) || IsIconic(fence.window) || fence.appearance.hideItems) return;
    const auto count = SendMessageW(fence.list, LB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    RECT area{};
    GetClientRect(fence.window, &area);
    const int full = std::max(1L, fence.preferredBounds.bottom - fence.preferredBounds.top);
    const int body = std::max(1, full - HeaderHeight(fence) - ScaleForFence(fence, 16));
    if (area.bottom < full) area.bottom = body;
    const int target = fence.appearance.iconGrid ? std::max(ScaleForFence(fence, 104), IconPixels(fence) + ScaleForFence(fence, 24))
        : std::max(ScaleForFence(fence, 174), IconPixels(fence) + ScaleForFence(fence, 116));
    const int rail = std::min(static_cast<int>(area.right), ScaleForFence(fence, 10));
    const int columns = GridView(fence)
        ? std::max(1, (static_cast<int>(area.right) - rail) / std::max(1, target)) : 1;
    const int rows = std::max(1, body / std::max(1, RowHeight(fence)));
    const int visible = std::min(static_cast<int>(count), (rows + 1) * columns);
    const int start = GridView(fence) ? fence.firstGridRow * columns
        : static_cast<int>(SendMessageW(fence.list, LB_GETTOPINDEX, 0, 0));
    const int limit = std::min(static_cast<int>(count), std::max(0, start) + visible);
    for (int index = std::max(0, start); index < limit; ++index) {
        const auto label = ReadItem(fence.list, index);
        if (!label) continue;
        icons::Request request{*label, IconPixels(fence), fence.appearance.iconTint, false};
        if (!fence.portalRoot.empty()) {
            const auto* entry = PortalEntry(fence, index);
            if (!entry) continue;
            request.path = (fence.listing.folder / entry->name).native();
            request.directory = entry->directory;
        }
        const bool desktopItem = fence.desktopItems.contains(request.path);
        const bool reference = !desktopItem && fence.portalRoot.empty() &&
            (fence.managedFolder.empty() || std::filesystem::path(request.path).parent_path() != fence.managedFolder);
        const auto& itemStyle = desktopItem ? fence.appearance.desktopStyle :
            reference ? fence.appearance.referenceStyle : fence.appearance.managedStyle;
        if (itemStyle.iconTint != layout::systemFenceColor) request.tint = itemStyle.iconTint;
        const auto mode = fence.appearance.itemView;
        if (!fence.appearance.iconGrid && fence.appearance.compactItems &&
            (mode == layout::ItemView::List || mode == layout::ItemView::Details))
            request.pixels = std::min(request.pixels, ScaleForFence(fence, 18));
        request.thumbnail = WantsImageThumbnail(fence, request.path, request.directory);
        fence.app.iconCache.GetBlocking(std::move(request));
    }
    fence.app.iconCache.Pump();
}

bool SaveLayout(Application& app, const Fence* excluded = nullptr);
std::uint32_t ScrollRow(const Fence& fence);
void RestoreScroll(Fence& fence, std::uint32_t row);

std::optional<layout::State> CaptureLayout(Application& app, const Fence* excluded = nullptr) {
    layout::State state;
    for (const auto& fence : app.fences) {
        if (fence.get() == excluded) {
            continue;
        }
        layout::FenceState saved;
        saved.bounds = fence->preferredBounds;
        saved.folder = fence->portalRoot.native();
        saved.tabGroup = fence->tabGroup;
        saved.activeTab = fence->activeTab;
        saved.tabOrder = fence->tabOrder;
        saved.desktopPage = fence->desktopPage;
        saved.mirroredPages = fence->mirroredPages;
        saved.placements = fence->placements;
        saved.appearance = fence->appearance;
        saved.managedFolder = fence->managedFolder.native();
        saved.type = fence->type;
        saved.rolledUp = fence->rolledUp;
        saved.scrollRow = ScrollRow(*fence);
        saved.portalFolder = fence->listing.folder.native();
        saved.maximized = IsZoomed(fence->window) != FALSE;
        saved.minimized = IsIconic(fence->window) != FALSE;
        if (!desktop::FindPlacement(app.topology, saved.placements)) {
            if (const auto placement = desktop::RecordPlacement(app.topology,
                    {fence->preferredBounds, fence->desktopPage})) {
                desktop::RememberPlacement(saved.placements, *placement);
            }
        }
        if (!saved.folder.empty()) {
            state.push_back(std::move(saved));
            continue;
        }
        if (TodoFence(*fence)) {
            state.push_back(std::move(saved));
            continue;
        }
        const auto count = SendMessageW(fence->list, LB_GETCOUNT, 0, 0);
        if (count == LB_ERR) {
            return std::nullopt;
        }
        std::vector<std::pair<LRESULT, std::wstring>> order;
        order.reserve(count);
        for (LRESULT index = 0; index < count; ++index) {
            auto path = ReadItem(fence->list, index);
            if (!path) {
                return std::nullopt;
            }
            order.emplace_back(SendMessageW(fence->list, LB_GETITEMDATA, index, 0), std::move(*path));
        }
        std::sort(order.begin(), order.end());
        for (auto& [index, path] : order) {
            if (fence->desktopItems.contains(path)) saved.desktopItems.push_back(path);
            saved.paths.push_back(std::move(path));
        }
        for (const auto& path : fence->shelvedItems) {
            if (fence->desktopItems.contains(path)) saved.desktopItems.push_back(path);
            saved.paths.push_back(path);
        }
        state.push_back(std::move(saved));
    }
    layout::NormalizeTabs(state);
    return state;
}

bool SaveLayout(Application& app, const Fence* excluded) {
    const auto state = CaptureLayout(app, excluded);
    const bool saved = state && layout::Save(app.layoutFile, *state,
        {app.fencesHidden, app.desktopMode, app.pinned});
    if (saved && app.snapshotOnChange && !app.savingSnapshot && app.tray)
        SetTimer(app.tray, snapshotChangeTimer, 8000, nullptr);
    return saved;
}

std::uint32_t ScrollRow(const Fence& fence) {
    if (!fence.list || !IsWindow(fence.list)) return 0;
    const auto row = GridView(fence) ? fence.firstGridRow :
        SendMessageW(fence.list, LB_GETTOPINDEX, 0, 0);
    return row > 0 ? static_cast<std::uint32_t>(row) : 0;
}

void RestoreScroll(Fence& fence, std::uint32_t row) {
    if (!row || !fence.list) return;
    if (GridView(fence)) {
        const auto grid = MeasureGrid(fence);
        fence.firstGridRow = std::clamp(static_cast<int>(row), 0, grid.LastStart());
        InvalidateRect(fence.list, nullptr, FALSE);
    } else {
        SendMessageW(fence.list, LB_SETTOPINDEX, row, 0);
    }
}

bool SaveChanges(Fence& fence) {
    if (SaveLayout(fence.app)) {
        for (const auto& entry : fence.app.fences) {
            entry->saveFailed = false;
            UpdateTitle(*entry);
        }
        return true;
    } else {
        fence.saveFailed = true;
        UpdateTitle(fence);
        return false;
    }
}

bool ChangeItemView(Fence& fence, const layout::Appearance& style) {
    const auto previous = fence.appearance;
    fence.appearance = style;
    if (!SaveChanges(fence)) {
        fence.appearance = previous;
        return false;
    }
    if (GridView(previous) != GridView(style)) {
        fence.firstGridRow = 0;
        if (GridView(style)) {
            ShowScrollBar(fence.list, SB_VERT, FALSE);
        } else {
            const auto count = SendMessageW(fence.list, LB_GETCOUNT, 0, 0);
            ShowScrollBar(fence.list, SB_VERT, FALSE);
            SetScrollRange(fence.list, SB_VERT, 0, static_cast<int>(std::max<LRESULT>(0, count - 1)), FALSE);
            SendMessageW(fence.list, LB_SETTOPINDEX, 0, 0);
        }
    }
    UpdateRowHeight(fence);
    ResizeFenceChildren(fence);
    if (previous.previewPane != style.previewPane) {
        fence.panePath.clear();
        fence.paneImage.reset();
        fence.panePreview.clear();
    }
    UpdateSidePane(fence);
    ShowWindow(fence.list, Collapsed(fence) || style.hideItems || TodoFence(fence) ? SW_HIDE : SW_SHOWNA);
    RedrawWindow(fence.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    return true;
}

void PositionFence(Fence& fence, RECT bounds, bool redraw) {
    bounds = layout::FitToDisplay(bounds);
    const int full = std::max(1L, bounds.bottom - bounds.top);
    const int height = Collapsed(fence) ? HeaderHeight(fence) : full;
    const int top = fence.appearance.headerAtBottom && height < full ? bounds.bottom - height : bounds.top;
    desktop::MoveOnScreen(fence.window, bounds.left, top, bounds.right - bounds.left,
                 height, SWP_NOACTIVATE | (redraw ? 0 : SWP_NOREDRAW));
}

HRGN CreateFenceShapeRegion(const Fence& fence, int width, int height) {
    if (width <= 0 || height <= 0) return nullptr;
    const int radius = std::min({ScaleForFence(fence, fence.appearance.radius), width / 2, height / 2});
    if (!radius || fence.appearance.corners == layout::Corners::Square) {
        return CreateRectRgn(0, 0, width + 1, height + 1);
    }
    if (fence.appearance.corners == layout::Corners::Rounded) {
        return CreateRoundRectRgn(0, 0, width + 1, height + 1, radius * 2, radius * 2);
    }
    constexpr double quarter = 1.5707963267948966;
    const POINT centers[]{{width - radius, radius}, {width - radius, height - radius},
                          {radius, height - radius}, {radius, radius}};
    std::array<POINT, 36> points{};
    for (int corner = 0; corner < 4; ++corner) {
        for (int step = 0; step <= 8; ++step) {
            const double angle = (corner - 1 + step / 8.0) * quarter;
            const auto component = [radius](double value) {
                return std::lround(radius * std::copysign(std::sqrt(std::abs(value)), value));
            };
            points[corner * 9 + step] = {centers[corner].x + component(std::cos(angle)),
                                          centers[corner].y + component(std::sin(angle))};
        }
    }
    return CreatePolygonRgn(points.data(), static_cast<int>(points.size()), WINDING);
}

void UpdateShape(Fence& fence, const RECT& area, bool redraw) {
    const int width = area.right, height = area.bottom;
    const int radius = std::min({ScaleForFence(fence, fence.appearance.radius), width / 2, height / 2});
    const auto corners = fence.appearance.corners;
    if (width <= 0 || height <= 0 || (fence.shapeSize.cx == width && fence.shapeSize.cy == height &&
        fence.shapeRadius == radius && fence.shapeCorners == corners)) return;
    const bool hadShape = fence.shapeRadius > 0 && fence.shapeCorners != layout::Corners::Square;
    const bool firstLayout = fence.shapeRadius < 0;
    fence.shapeSize = {width, height};
    fence.shapeRadius = radius;
    fence.shapeCorners = corners;
    const auto preference = DWMWCP_DONOTROUND;
    if (firstLayout) DwmSetWindowAttribute(fence.window, DWMWA_WINDOW_CORNER_PREFERENCE, &preference, sizeof(preference));
    if (!radius || corners == layout::Corners::Square) {
        if (hadShape) SetWindowRgn(fence.window, nullptr, redraw);
        return;
    }
    HRGN region = CreateFenceShapeRegion(fence, width, height);
    if (region && !SetWindowRgn(fence.window, region, redraw)) DeleteObject(region);
}

void EnsureTodoView(Fence& fence) {
    if (!TodoFence(fence) || fence.todoPluginView || Collapsed(fence) || fence.appearance.hideItems) return;
    LoadTodoPlugin(fence);
    if (!fence.todoPlugin) return;
    DeskFencesTodoHost host{};
    host.api = deskFencesTodoApi;
    host.fence = fence.window;
    host.parent = fence.window;
    host.context = &fence;
    host.body = fence.bodyColor;
    host.ink = fence.backgroundText;
    host.accent = fence.headerText;
    host.font = fence.bodyFont;
    host.dpi = GetDpiForWindow(fence.window);
    host.layoutFile = fence.app.layoutFile.c_str();
    host.status = [](void* context, const wchar_t* text) {
        auto& owner = *static_cast<Fence*>(context);
        owner.status = text && *text ? L" \u00b7 " + std::wstring(text) : L"";
        UpdateTitle(owner);
    };
    host.changed = [](void*) {};
    host.defer = [](void* context, UINT message) {
        auto& owner = *static_cast<Fence*>(context);
        if (owner.app.tray) PostMessageW(owner.app.tray, message, 0, reinterpret_cast<LPARAM>(owner.window));
    };
    host.dialog = [](void*, HINSTANCE instance, const DLGTEMPLATE* resource,
                     HWND owner, DLGPROC procedure, LPARAM data) {
        return ui::ShowDialogTemplate(instance, resource, owner, procedure, data);
    };
    fence.todoPluginView = fence.todoPlugin->create(&host, 0, 0, 0, 0);
    if (fence.todoPluginView) {
        ShowWindow(fence.list, SW_HIDE);
        ResizeFenceChildren(fence, false);
        return;
    }
}

RECT ContentScreenRect(const Fence& fence) {
    RECT area{};
    GetClientRect(fence.window, &area);
    const int header = HeaderHeight(fence);
    const bool bottom = HeaderAnchoredBottom(fence);
    const int inset = ScaleForFence(fence, 8);
    const int headerTop = bottom ? std::max(0, static_cast<int>(area.bottom) - header) : 0;
    const int top = bottom ? inset : header + inset;
    const int contentBottom = bottom ? headerTop - inset : area.bottom - inset;
    RECT content{inset, top, std::max<LONG>(inset, area.right - inset), std::max<LONG>(top, contentBottom)};
    MapWindowPoints(fence.window, nullptr, reinterpret_cast<POINT*>(&content), 2);
    return content;
}

// The icon this fence placed under a screen point, or nothing when the point misses them all.
std::optional<std::filesystem::path> IconUnder(const Fence& fence, POINT screen) {
    const RECT content = ContentScreenRect(fence);
    if (screen.x < content.left || screen.x >= content.right ||
        screen.y < content.top || screen.y >= content.bottom) return std::nullopt;
    const POINT spacing = desktop::IconGridSpacing();
    const int width = std::max(static_cast<int>(spacing.x), 32);
    const int height = std::max(static_cast<int>(spacing.y), 32);
    const int slopX = width / 8;
    const int slopY = height / 8;
    std::vector<iconpages::LiveIcon> live;
    if (!iconpages::ReadLive(live)) return std::nullopt;
    for (const auto& icon : live) {
        if (icon.id.empty() || std::none_of(fence.desktopItems.begin(), fence.desktopItems.end(),
                [&](const std::wstring& path) { return desktop::SamePath(path, icon.id); })) continue;
        if (screen.x >= icon.at.x - slopX && screen.x < icon.at.x + width &&
            screen.y >= icon.at.y - slopY && screen.y < icon.at.y + height)
            return std::filesystem::path(icon.id);
    }
    return std::nullopt;
}

void PlaceFenceIcons(Fence& fence) {
    if (!UsesDesktopIcons(fence) || Collapsed(fence) || fence.appearance.hideItems ||
        !IsWindowVisible(fence.window)) {
        fence_shell::DestroyBackdrop(fence.iconBackdrop);
        return;
    }
    const RECT content = ContentScreenRect(fence);
    std::vector<std::wstring> paths;
    const auto count = SendMessageW(fence.list, LB_GETCOUNT, 0, 0);
    for (LRESULT index = 0; index < count; ++index) {
        if (auto path = ReadItem(fence.list, index)) paths.push_back(std::move(*path));
    }
    fence_shell::MoveBackdrop(fence.iconBackdrop, content, fence.bodyColor);
    const int missing = fence_shell::PlaceDesktopIcons(content, paths, fence.iconAnchor);
    if (missing && fence.app.tray) SetTimer(fence.app.tray, iconPlaceTimer, 400, nullptr);
}

bool ItemsLiveIn(const Fence& fence, const std::filesystem::path& folder) {
    if (folder.empty() || !fence.list) return false;
    const auto count = SendMessageW(fence.list, LB_GETCOUNT, 0, 0);
    if (count <= 0) return false;
    const auto root = folder.lexically_normal().native();
    for (LRESULT index = 0; index < count; ++index) {
        const auto path = ReadItem(fence.list, index);
        if (!path) return false;
        const auto parent = std::filesystem::path(*path).parent_path().lexically_normal().native();
        if (CompareStringOrdinal(parent.c_str(), -1, root.c_str(), -1, TRUE) != CSTR_EQUAL) return false;
    }
    return true;
}

void RefreshFenceFolder(Fence& fence) {
    // A managed folder can be empty while the fence still lists desktop files. Only replace the
    // icons when this view really is that folder; otherwise the white Explorer pane hides them.
    const bool folder = !TodoFence(fence) &&
        (!fence.portalRoot.empty() || ItemsLiveIn(fence, fence.managedFolder));
    if (!folder || Collapsed(fence) || fence.appearance.hideItems || !IsWindowVisible(fence.window)) {
        fence_shell::CloseFolder(fence.folderBrowser);
        fence.shownFolder.clear();
        if (fence.list && !TodoFence(fence)) ShowWindow(fence.list, SW_SHOWNA);
        return;
    }
    const auto path = !fence.portalRoot.empty()
        ? (fence.listing.folder.empty() ? fence.portalRoot : fence.listing.folder)
        : fence.managedFolder;
    RECT area{};
    GetClientRect(fence.window, &area);
    const int header = HeaderHeight(fence);
    const bool bottom = HeaderAnchoredBottom(fence);
    const int inset = ScaleForFence(fence, 8);
    const int headerTop = bottom ? std::max(0, static_cast<int>(area.bottom) - header) : 0;
    RECT content{inset, bottom ? inset : header + inset,
        std::max<LONG>(inset, area.right - inset),
        std::max<LONG>(inset, bottom ? headerTop - inset : area.bottom - inset)};
    int mode = fence.appearance.itemView == layout::ItemView::Details ? FVM_DETAILS :
        fence.appearance.itemView == layout::ItemView::Tiles ? FVM_TILE :
        fence.appearance.itemView == layout::ItemView::Content ? FVM_CONTENT :
        fence.appearance.iconGrid ? FVM_ICON : FVM_LIST;
    if (fence.appearance.imageThumbnails && mode == FVM_ICON) mode = FVM_THUMBNAIL;
    if (fence_shell::OpenFolder(fence.folderBrowser, fence.window, content, path,
            fence.portalRoot.empty(), mode, IconPixels(fence), fence.shownFolder)) {
        ShowWindow(fence.list, SW_HIDE);
    }
}

void ResizeFenceChildren(Fence& fence, bool redraw) {
    RECT area{};
    GetClientRect(fence.window, &area);
    UpdateShape(fence, area, redraw);
    const int header = HeaderHeight(fence);
    const bool bottom = HeaderAnchoredBottom(fence);
    const int inset = ScaleForFence(fence, 8);
    const int headerTop = bottom ? std::max(0, static_cast<int>(area.bottom) - header) : 0;
    int strip = bottom ? inset : header + inset;
    const int contentBottom = bottom ? headerTop - inset : area.bottom - inset;
    if (fence.tabs && !Collapsed(fence)) {
        RECT tab{};
        const int height = TabCtrl_GetItemRect(fence.tabs, 0, &tab) ? tab.bottom + 2 : ScaleForFence(fence, 25);
        MoveWindow(fence.tabs, inset, strip, std::max(0L, area.right - 2 * inset), height, redraw);
        strip += height;
    }
    LONG width = std::max(0L, area.right - 2 * inset);
    fence.sidePane = {};
    fence.detailsHeader = {};
    if (!Collapsed(fence) && !fence.appearance.hideItems && (fence.appearance.detailsPane || fence.appearance.previewPane)
        && width >= ScaleForFence(fence, 185)) {
        const auto paneWidth = std::min<LONG>(width * 43 / 100, ScaleForFence(fence, 230));
        width -= paneWidth + inset;
        fence.sidePane = {width + 2 * inset, strip, area.right - inset, contentBottom};
    }
    if (!Collapsed(fence) && !fence.appearance.hideItems && fence.appearance.itemView == layout::ItemView::Details
        && width > ScaleForFence(fence, 235)) {
        fence.detailsHeader = {inset, strip, inset + width, strip + ScaleForFence(fence, 23)};
        strip = fence.detailsHeader.bottom;
    }
    MoveWindow(fence.list, inset, strip, width,
               std::max(0, contentBottom - strip), redraw);
    if (UsesDesktopIcons(fence) && !Collapsed(fence) && !fence.appearance.hideItems) {
        ShowWindow(fence.list, SW_HIDE);
        PlaceFenceIcons(fence);
    } else {
        fence_shell::DestroyBackdrop(fence.iconBackdrop);
    }
    if (!TodoFence(fence)) RefreshFenceFolder(fence);
    if (fence.todoPluginView) {
        ShowWindow(fence.list, SW_HIDE);
        if (fence.todoPlugin && fence.todoPlugin->resize)
            fence.todoPlugin->resize(fence.todoPluginView, inset, strip, width, std::max(0, contentBottom - strip));
    }
}

void RefreshRollup(Fence& fence) {
    StopRollupAnimation(fence);
    fence.quietResize = true;
    PositionFence(fence, fence.preferredBounds, false);
    fence.quietResize = false;
    ResizeFenceChildren(fence, false);
    if (!Collapsed(fence) && !fence.appearance.hideItems) EnsureTodoView(fence);
    ShowWindow(fence.list, Collapsed(fence) || fence.appearance.hideItems || TodoFence(fence) ? SW_HIDE : SW_SHOWNA);
    if (fence.todoPluginView) ShowWindow(fence.todoPluginView,
        Collapsed(fence) || fence.appearance.hideItems ? SW_HIDE : SW_SHOWNA);
    if (fence.tabs) ShowWindow(fence.tabs, Collapsed(fence) ? SW_HIDE : SW_SHOWNA);
    if (Collapsed(fence)) WarmItemIcons(fence);
    RedrawWindow(fence.window, nullptr, nullptr,
        RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void ToggleRollup(Fence& fence, bool hint = false) {
    if (IsIconic(fence.window) || IsZoomed(fence.window)) {
        ShowWindow(fence.window, SW_RESTORE);
    }
    if (!fence.rolledUp) {
        GetWindowRect(fence.window, &fence.preferredBounds);
        SharePlacement(fence, false);
    }
    fence.rolledUp = !fence.rolledUp;
    fence.hoverExpanded = false;
    RefreshRollup(fence);
    CheckMenuItem(fence.actions, rollupId, MF_BYCOMMAND |
                  (fence.rolledUp ? MF_CHECKED : MF_UNCHECKED));
    SaveChanges(fence);
    if (hint && fence.rolledUp && !fence.appearance.hideRollupHint && !fence.rollupHintShown) {
        fence.rollupHintShown = fence.showingRollupHint = true;
        if (appearance::RollupHint(fence.app.instance, fence.window)) {
            fence.appearance.hideRollupHint = true;
            SaveChanges(fence);
        }
        fence.showingRollupHint = false;
    }
}

void SetPeekLevel(HWND window, bool peeking) {
    SetWindowPos(window, peeking ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void RefreshVisibleFences(Application& app) {
    for (const auto& fence : app.fences) {
        if ((!app.peeking && app.fencesHidden) || !IsSelectedFence(*fence) || !IsOnCurrentPage(*fence)) {
            ShowWindow(fence->window, SW_HIDE);
        }
    }
    if (!app.fencesHidden || app.peeking) {
        for (const auto& fence : app.fences) {
            if (IsSelectedFence(*fence) && IsOnCurrentPage(*fence) && !IsWindowVisible(fence->window)) {
                PositionFence(*fence, fence->preferredBounds);
                SetPeekLevel(fence->window, app.peeking);
                if (app.desktopMode && !app.peeking) ShowFenceAtDesktopDepth(*fence);
                else ShowWindow(fence->window, SW_SHOWNOACTIVATE);
            }
        }
    }
    if (std::none_of(app.fences.begin(), app.fences.end(),
            [](const auto& fence) { return IsWindowVisible(fence->list) && !IsIconic(fence->window); })) {
        app.iconCache.Clear();
    }
    SyncDesktop(app);
    for (const auto& fence : app.fences) UpdateFade(*fence, app.peeking);
}

void ReconcileTopology(Application& app) {
    if (app.fences.empty()) return;
    if (std::any_of(app.fences.begin(), app.fences.end(), [](const auto& fence) { return fence->movingTitle; })) {
        SetTimer(app.tray, topologyTimer, 200, nullptr);
        return;
    }
    auto next = desktop::ReadTopology();
    if (!next.identity || desktop::SameWorkAreas(app.topology, next)) return;
    for (const auto& fence : app.fences) {
        const desktop::Placement current{fence->preferredBounds, fence->desktopPage};
        const auto* remembered = desktop::FindPlacement(app.topology, fence->placements);
        const auto previous = remembered ? std::optional(*remembered) : desktop::RecordPlacement(app.topology, current);
        if (!remembered && previous) desktop::RememberPlacement(fence->placements, *previous);
        const auto placed = desktop::ResolvePlacement(next, fence->placements, current, previous);
        fence->preferredBounds = placed.bounds;
        fence->desktopPage = placed.page;
        const auto monitor = FenceMonitor(*fence);
        if (fence->desktopPage >= PageCount(app,monitor)) {
            app.pageOptions.counts[DisplayIdentity(app,monitor)] = fence->desktopPage + 1;
            pages::Save(app.layoutFile,app.pageOptions);
        }
        if (const auto* known = desktop::FindPlacement(next, fence->placements)) {
            desktop::RememberPlacement(fence->placements, *known);
        } else {
            if (const auto updated = desktop::RecordPlacement(next, placed)) {
                desktop::RememberPlacement(fence->placements, *updated);
            }
        }
    }
    app.topology = std::move(next);
    for (const auto& fence : app.fences) {
        const auto count = PageCount(app,FenceMonitor(*fence));
        if (fence->desktopPage >= count) {
            fence->desktopPage = count - 1;
            std::erase_if(fence->mirroredPages, [count](std::uint32_t page) { return page >= count; });
            SharePlacement(*fence);
        } else {
            const auto before = fence->mirroredPages.size();
            std::erase_if(fence->mirroredPages, [count](std::uint32_t page) { return page >= count; });
            if (fence->mirroredPages.size() != before) SharePlacement(*fence);
        }
        if (!IsIconic(fence->window) && !IsZoomed(fence->window)) {
            PositionFence(*fence, fence->preferredBounds);
        }
    }
    RefreshVisibleFences(app);
    SaveChanges(*app.fences.front());
}

void ApplyIconPages(Application& app);
std::vector<std::wstring> FenceIconIds(const Application& app);
bool SameIconId(std::wstring_view left, std::wstring_view right);
void CarryHeldIcons(Application& app, HMONITOR monitor, std::uint32_t page) {
    if (!app.pageIconDrag || app.pageCarried.empty()) return;
    // Only the page under the held icons turns under them.
    if (monitor != CursorMonitor()) return;
    const auto display = DisplayIdentity(app, monitor);
    if (!display) return;
    std::vector<iconpages::LiveIcon> claim;
    claim.reserve(app.pageCarried.size());
    for (const auto& icon : app.pageCarried) claim.push_back({icon.id, icon.origin, true});
    iconpages::Claim(app.iconPages, claim, FenceIconIds(app), display, page);
    iconpages::Save(app.layoutFile, app.iconPages);
    app.pageIconCarried = true;
}

void RememberIconSelection(Application& app) {
    app.pageSelection.clear();
    if (app.pageIconDrag || !app.pageOptions.enabled) return;
    std::vector<iconpages::LiveIcon> live;
    if (!iconpages::ReadLive(live)) return;
    const auto fences = FenceIconIds(app);
    for (auto& icon : live) {
        if (!icon.selected || icon.id.empty()) continue;
        if (std::none_of(fences.begin(), fences.end(),
                [&](const std::wstring& id) { return SameIconId(id, icon.id); }))
            app.pageSelection.push_back(std::move(icon));
    }
}

void SelectDesktopPage(Application& app, HMONITOR monitor, std::uint32_t page) {
    if (!app.pageOptions.enabled || page >= PageCount(app,monitor) || (page != 0 && !CanSwitchPage(app))) {
        return;
    }
    // Icons held in a drag go with the page however it is turned: the screen edge, a hotkey,
    // the Alt keys, the wheel.
    CarryHeldIcons(app, monitor, page);
    RememberIconSelection(app);
    SetActivePage(app, monitor, page);
    if (app.pageEditor) pages::SyncCurrentPage(*app.pageEditor,monitor);
    if (app.pageOptions.reveal) app.fencesHidden = false;
    // Park the other page before the new page's fences appear, or its icons paint on this one.
    ApplyIconPages(app);
    RefreshVisibleFences(app);
    pages::ShowIndicator(app.instance,monitor,page,PageCount(app,monitor),app.pageOptions,app.layoutFile);
}

std::vector<std::wstring> FenceIconIds(const Application& app) {
    std::vector<std::wstring> ids;
    for (const auto& fence : app.fences) {
        if (!UsesDesktopIcons(*fence)) continue;
        const auto count = SendMessageW(fence->list, LB_GETCOUNT, 0, 0);
        for (LRESULT index = 0; index < count; ++index) {
            if (auto path = ReadItem(fence->list, index)) ids.push_back(std::move(*path));
        }
    }
    return ids;
}

iconpages::Screen IconScreen() {
    iconpages::Screen screen;
    screen.area.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    screen.area.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    screen.area.right = screen.area.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    screen.area.bottom = screen.area.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    screen.park = {screen.area.left - 4000, screen.area.top - 4000};
    return screen;
}

void ArrangeDesktopIconsNow(Application& app);

void ApplyIconPages(Application& app) {
    if (!app.tray || (!app.pageOptions.enabled && app.iconPages.empty())) return;
    // Posted, the other page stays on screen until the message runs. Move the icons before
    // the caller returns to the pump, so a page change does not paint them first.
    ArrangeDesktopIconsNow(app);
}

void HoldIconPositions(Application& app) {
    const bool arranged = app.autoArrangeKnown ? app.autoArrange : desktop::IconAutoArrange();
    if (arranged) {
        app.autoArrange = false;
        app.autoArrangeKnown = true;
        desktop::SetIconAutoArrange(false);
        desktop::SaveIconAutoArrange(app.layoutFile, false);
    }
    // Snap-to-grid stays on after auto-arrange is turned off, and it drags every parked
    // icon back onto the first column. It stays off for as long as any icon is parked,
    // not only while icons are being moved.
    if (app.iconSnapHeld) {
        // Explorer starting again, or the desktop's View menu, can have turned it back on.
        if (desktop::IconSnap()) desktop::SetIconSnap(false);
        return;
    }
    desktop::HoldIconSnap(app.layoutFile);
    app.iconSnapHeld = true;
}

bool SameIconId(std::wstring_view left, std::wstring_view right) {
    return CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
        right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

RECT WorkOf(const Application& app, POINT at) {
    const auto display = std::find_if(app.topology.displays.begin(), app.topology.displays.end(),
        [&](const desktop::Display& item) {
            return at.x >= item.work.left && at.x < item.work.right &&
                at.y >= item.work.top && at.y < item.work.bottom;
        });
    if (display != app.topology.displays.end()) return display->work;
    const HMONITOR monitor = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcWork;
    return {0, 0, 0, 0};
}

struct IconLattice {
    POINT spacing{};
    POINT origin{};
    POINT margin{};
};

IconLattice ReadIconLattice() {
    IconLattice lattice;
    lattice.spacing = desktop::IconGridSpacing();
    // Positions come back in screen coordinates. The shell grid starts at the icon list, not at
    // each monitor's work-area corner, or a second monitor's icons land between the rows.
    if (const HWND list = desktop::FindIconList()) ClientToScreen(list, &lattice.origin);
    const int image = desktop::IconImageSize();
    // The glyph is centered in the column and drawn past the stored point. On this desktop the
    // top of the glyph sits below that point, so only the left edge is pulled in, and only by
    // the overhang. A whole cell would leave a gap and put the icon on the next column.
    if (image > 0 && lattice.spacing.x > image)
        lattice.margin.x = std::min<LONG>((lattice.spacing.x - image) / 2, 24);
    return lattice;
}

POINT GridPoint(const Application& app, POINT at, const IconLattice& lattice) {
    return iconpages::SnapToGrid(at, WorkOf(app, at), lattice.spacing.x, lattice.spacing.y,
        lattice.origin, lattice.margin);
}

POINT GridPoint(const Application& app, POINT at) {
    return GridPoint(app, at, ReadIconLattice());
}

void QuantizeDesktopIcons(Application& app) {
    std::vector<iconpages::LiveIcon> before;
    if (!iconpages::ReadLive(before)) return;
    const auto fences = FenceIconIds(app);
    const auto blocked = [&](const std::wstring& id) {
        return std::any_of(fences.begin(), fences.end(),
            [&](const std::wstring& fenceId) { return SameIconId(fenceId, id); });
    };
    const auto screen = IconScreen();
    const auto parked = [&](const std::wstring& id) {
        return std::any_of(app.pageIconsParked.begin(), app.pageIconsParked.end(),
            [&](const std::wstring& parkedId) { return SameIconId(parkedId, id); });
    };
    // Move only the icons that are on screen and not inside a fence or on another page.
    // The shell's own arrange pulls parked icons onto the first column, so it is not used.
    std::vector<iconpages::Move> moves;
    std::vector<iconpages::LiveIcon> placed;
    const IconLattice lattice = ReadIconLattice();
    for (const auto& icon : before) {
        if (icon.id.empty() || blocked(icon.id) || parked(icon.id)) continue;
        if (icon.at.x < screen.area.left || icon.at.x >= screen.area.right ||
            icon.at.y < screen.area.top || icon.at.y >= screen.area.bottom) continue;
        const POINT cell = GridPoint(app, icon.at, lattice);
        placed.push_back({icon.id, cell, icon.selected});
        if (cell.x != icon.at.x || cell.y != icon.at.y) moves.push_back({icon.id, cell});
    }
    if (!moves.empty()) iconpages::MoveTo(moves);
    if (!app.pageOptions.enabled && app.iconPages.empty()) return;
    bool changed = false;
    for (const auto& display : app.topology.displays) {
        std::vector<iconpages::LiveIcon> onDisplay;
        for (const auto& icon : placed) {
            if (MonitorFromPoint(icon.at, MONITOR_DEFAULTTONULL) == display.handle) onDisplay.push_back(icon);
        }
        if (onDisplay.empty()) continue;
        if (iconpages::Claim(app.iconPages, onDisplay, fences, display.identity, ActivePage(app, display.handle)))
            changed = true;
    }
    if (changed) iconpages::Save(app.layoutFile, app.iconPages);
}

void ApplyIconAlign(Application& app) {
    if (app.iconSnapHeld) {
        desktop::NoteHeldIconSnap(app.layoutFile, app.pageOptions.iconAlign);
    } else {
        desktop::SetIconSnap(app.pageOptions.iconAlign);
    }
    // The flag does not move icons that are already placed, and a held snap stays off so
    // parked icons are not pulled to the first column. Either way the ones on screen move now,
    // and a later drop is pulled back onto the same cell.
    if (app.pageOptions.iconAlign) {
        QuantizeDesktopIcons(app);
        if (app.tray) SetTimer(app.tray, iconParkTimer, iconParkPoll, nullptr);
    } else if (app.pageIconsParked.empty() && app.tray) {
        KillTimer(app.tray, iconParkTimer);
    }
}

void ReleaseIconPositions(Application& app) {
    if (!app.iconSnapHeld) return;
    if (!app.pageIconsParked.empty()) return;
    app.iconSnapHeld = false;
    desktop::ReleaseIconSnap(app.layoutFile);
    if (app.pageOptions.iconAlign) {
        desktop::SetIconSnap(true);
        QuantizeDesktopIcons(app);
    }
}

// Whether an icon saved by an earlier run sits on a page that is not showing. Turning
// alignment back on at start would drag all of those onto the screen.
bool ParkedByEarlierRun(const Application& app) {
    if (!app.pageOptions.enabled) return false;
    for (const auto& item : app.iconPages) {
        const auto page = app.displayPages.find(item.display);
        if (item.page != (page == app.displayPages.end() ? 0u : page->second)) return true;
    }
    return false;
}

// The shell applies a position after SelectAndPositionItems returns. Snap has to stay
// off until those retries finish, or the late move lands back on the first column.
void QueueIconSettle(Application& app, const std::vector<iconpages::Move>& moves) {
    for (const auto& move : moves) {
        const auto found = std::find_if(app.pageIconSettle.begin(), app.pageIconSettle.end(),
            [&](const iconpages::Move& pending) { return SameIconId(pending.id, move.id); });
        if (found == app.pageIconSettle.end()) app.pageIconSettle.push_back(move);
        else found->at = move.at;
    }
    app.pageIconSettleLeft = 2;
    if (app.tray) SetTimer(app.tray, iconDragSettleTimer, 200, nullptr);
}

void ArrangeDesktopIconsNow(Application& app) {
    if (app.pageIconDropPending) return;
    if (!app.pageOptions.enabled && app.iconPages.empty()) return;
    std::vector<iconpages::LiveIcon> live;
    if (!iconpages::ReadLive(live, &app.pageIconTotal)) return;
    const auto screen = IconScreen();
    const auto fences = FenceIconIds(app);
    bool changed = false;
    // The first pass after a start: an icon an earlier run parked, which the shell has
    // dragged back since, keeps the home that run saved.
    if (!app.iconPagesSeeded && app.pageOptions.enabled) {
        app.pageIconsParked.clear();
        for (const auto& item : app.iconPages) {
            const auto page = app.displayPages.find(item.display);
            const bool elsewhere = item.page != (page == app.displayPages.end() ? 0u : page->second);
            if (elsewhere && !std::any_of(fences.begin(), fences.end(), [&](const std::wstring& id) {
                    return SameIconId(id, item.id); }))
                app.pageIconsParked.push_back(item.id);
        }
    }
    if (app.pageOptions.enabled && !app.topology.displays.empty()) {
        std::vector<iconpages::Monitor> monitors;
        monitors.reserve(app.topology.displays.size());
        for (const auto& display : app.topology.displays) {
            const auto page = app.displayPages.find(display.identity);
            monitors.push_back({display.identity, display.work,
                page == app.displayPages.end() ? 0u : page->second});
        }
        const bool seed = !app.iconPagesSeeded;
        // A file deleted since still has a home here, and would keep a real icon off that cell.
        if (iconpages::ForgetMissing(app.iconPages, live, fences)) changed = true;
        if (iconpages::Adopt(app.iconPages, live, fences, monitors, screen.area, seed)) changed = true;
        const POINT cell = app.pageOptions.iconAlign ? desktop::IconGridSpacing()
            : POINT{std::max(GetSystemMetrics(SM_CXICONSPACING), 32),
                std::max(GetSystemMetrics(SM_CYICONSPACING), 32)};
        if (iconpages::Separate(app.iconPages, fences, monitors, cell.x, cell.y)) changed = true;
        if (!live.empty()) app.iconPagesSeeded = true;
    }
    const bool tracking = app.pageOptions.enabled;
    auto arranged = iconpages::Arrange(app.iconPages, live, app.displayPages, screen, fences,
        app.pageIconsParked, !tracking, !tracking);
    // Rewriting the live copy and letting Arrange adopt it saved the cell as home and never
    // moved the icon, so a drop stayed on the half row. Move the real icon, and remember that spot.
    const IconLattice lattice = ReadIconLattice();
    // Alignment snaps onto the grid. With it off, a home already on the screen edge still has to
    // slide in, or the next arrange puts the icon back where the glyph is clipped.
    if (app.pageOptions.iconAlign || lattice.margin.x > 0 || lattice.margin.y > 0) {
        const bool align = app.pageOptions.iconAlign;
        const auto aimed = [&](POINT at) {
            if (align) return GridPoint(app, at, lattice);
            const RECT work = WorkOf(app, at);
            if (work.right <= work.left || work.bottom <= work.top) return at;
            if (lattice.margin.x > 0 && at.x >= work.left && at.x < work.left + lattice.margin.x)
                at.x = std::min(work.left + lattice.margin.x, work.right - 1);
            if (lattice.margin.y > 0 && at.y >= work.top && at.y < work.top + lattice.margin.y)
                at.y = std::min(work.top + lattice.margin.y, work.bottom - 1);
            return at;
        };
        const auto blocked = [&](const std::wstring& id) {
            return std::any_of(fences.begin(), fences.end(),
                [&](const std::wstring& fenceId) { return SameIconId(fenceId, id); });
        };
        const auto wasParked = [&](const std::wstring& id) {
            return std::any_of(app.pageIconsParked.begin(), app.pageIconsParked.end(),
                [&](const std::wstring& parkedId) { return SameIconId(parkedId, id); });
        };
        const auto off = [&](POINT at) {
            return at.x < screen.area.left || at.x >= screen.area.right ||
                at.y < screen.area.top || at.y >= screen.area.bottom;
        };
        const auto remember = [&](const std::wstring& id, POINT cell) {
            const auto found = std::find_if(arranged.assignments.begin(), arranged.assignments.end(),
                [&](const iconpages::Assignment& item) { return SameIconId(item.id, id); });
            if (found == arranged.assignments.end() || (found->home.x == cell.x && found->home.y == cell.y))
                return;
            found->home = cell;
            arranged.changed = true;
        };
        // Cells an icon already sits on are taken first, so snapping someone else onto that
        // cell cannot push them off it.
        std::vector<POINT> taken;
        const auto claimCell = [&](POINT cell) {
            if (std::any_of(taken.begin(), taken.end(), [&](POINT spot) {
                    return spot.x == cell.x && spot.y == cell.y; })) return false;
            taken.push_back(cell);
            return true;
        };
        const auto moving = [&](const std::wstring& id) {
            return std::any_of(arranged.moves.begin(), arranged.moves.end(),
                [&](const iconpages::Move& move) { return SameIconId(move.id, id); });
        };
        for (const auto& icon : live) {
            if (icon.id.empty() || blocked(icon.id) || wasParked(icon.id) || off(icon.at) || moving(icon.id)) continue;
            const POINT cell = aimed(icon.at);
            if (cell.x == icon.at.x && cell.y == icon.at.y) claimCell(cell);
        }
        for (auto& move : arranged.moves) {
            if (off(move.at)) continue;
            const POINT cell = aimed(move.at);
            if (!claimCell(cell)) continue;
            move.at = cell;
            remember(move.id, move.at);
        }
        for (const auto& icon : live) {
            if (icon.id.empty() || blocked(icon.id) || wasParked(icon.id) || off(icon.at) || moving(icon.id)) continue;
            const POINT cell = aimed(icon.at);
            if ((cell.x == icon.at.x && cell.y == icon.at.y) || !claimCell(cell)) continue;
            arranged.moves.push_back({icon.id, cell});
            remember(icon.id, cell);
        }
    }
    if (arranged.changed) changed = true;
    app.iconPages = std::move(arranged.assignments);
    app.pageIconsParked = std::move(arranged.parked);
    app.pageIconArrangedAt = GetTickCount64();
    app.pageIconShortSince = 0;
    if (changed) iconpages::Save(app.layoutFile, app.iconPages);
    if (app.pageIconDrag) {
        const auto carried = [&](const std::wstring& id) {
            return std::any_of(app.pageCarried.begin(), app.pageCarried.end(),
                [&](const CarriedIcon& icon) { return SameIconId(icon.id, id); });
        };
        std::erase_if(arranged.moves, [&](const iconpages::Move& move) { return carried(move.id); });
        std::erase_if(app.pageIconSettle, [&](const iconpages::Move& move) { return carried(move.id); });
    }
    const bool placing = app.pageOptions.enabled && !arranged.moves.empty();
    if (placing || !app.pageIconsParked.empty()) HoldIconPositions(app);
    iconpages::MoveTo(arranged.moves);
    if (placing) {
        if (app.tray) QueueIconSettle(app, arranged.moves);
        else ReleaseIconPositions(app);
    } else if (!arranged.moves.empty() && app.tray) {
        QueueIconSettle(app, arranged.moves);
    } else if (app.pageIconSettleLeft <= 0) {
        ReleaseIconPositions(app);
    }
    if (app.tray) {
        if (app.pageIconsParked.empty() && !app.pageOptions.iconAlign) KillTimer(app.tray, iconParkTimer);
        else SetTimer(app.tray, iconParkTimer, iconParkPoll, nullptr);
    }
    if (!arranged.moves.empty() && !app.pageIconDrag) {
        const auto monitor = CursorMonitor();
        pages::ShowIndicator(app.instance, monitor, ActivePage(app, monitor), PageCount(app, monitor),
            app.pageOptions, app.layoutFile);
    }
}

// A fence hides whatever the desktop drew under it, so no icon may stay there. Every icon
// whose cell meets a fence that is showing moves to the nearest free cell. An icon that
// belongs to a fence (desktop-icon mode) is that fence's own and stays. The same pass pulls
// up an icon whose glyph hangs past the work area, behind the taskbar: the shell lets its
// grid run below the taskbar. Called when a fence has been moved or sized, after a drop,
// and when the layout is arranged.
void ClearIconsFromFences(Application& app) {
    std::vector<RECT> covered;
    for (const auto& fence : app.fences) {
        if (!KeepFenceVisible(*fence) || !IsWindow(fence->window) || !IsWindowVisible(fence->window)) continue;
        RECT bounds{};
        if (GetWindowRect(fence->window, &bounds) && bounds.right > bounds.left && bounds.bottom > bounds.top)
            covered.push_back(bounds);
    }
    std::vector<iconpages::LiveIcon> live;
    if (!iconpages::ReadLive(live)) return;
    const auto screen = IconScreen().area;
    const auto fences = FenceIconIds(app);
    const IconLattice lattice = ReadIconLattice();
    std::vector<iconpages::Move> moves;
    for (const auto& display : app.topology.displays) {
        std::vector<POINT> taken;
        const auto moved = iconpages::ClearOf(live, covered, display.work, lattice.spacing.x, lattice.spacing.y,
            lattice.origin, lattice.margin, fences, taken);
        moves.insert(moves.end(), moved.begin(), moved.end());
    }
    if (moves.empty()) return;
    iconpages::MoveTo(moves);
    // The page bookkeeping keeps the spot each icon is at, so it is told where they went.
    if (app.pageOptions.enabled) {
        bool changed = false;
        for (const auto& move : moves) {
            const auto monitor = MonitorFromPoint(move.at, MONITOR_DEFAULTTONULL);
            const auto identity = DisplayIdentity(app, monitor);
            if (iconpages::Claim(app.iconPages, {{move.id, move.at, true}}, fences, identity, ActivePage(app, monitor))) changed = true;
        }
        if (changed) iconpages::Save(app.layoutFile, app.iconPages);
    }
    app.pageIconArrangedAt = GetTickCount64();
}

// A desktop refresh makes the shell lay the icons out again, the parked ones included,
// and alignment turned back on (Explorer starting again, the desktop's View menu) drags
// them onto the first column. The arrange parks them again. A list with fewer icons
// than before is one the shell is still filling: an icon the arrange has not read loses
// the home it had, so that waits.
void CheckParkedIcons(Application& app) {
    // The shell moves the icons a moment after they are arranged.
    if (app.pageIconDrag || app.pageIconDropPending || GetTickCount64() - app.pageIconArrangedAt < 600) return;
    iconpages::Spots spots;
    if (!iconpages::ReadSpots(IconScreen().area, spots)) return;
    const auto now = GetTickCount64();
    if (spots.total < app.pageIconTotal && now - std::exchange(app.pageIconShortSince,
            app.pageIconShortSince ? app.pageIconShortSince : now) < 1500) return;
    app.pageIconShortSince = 0;
    if (spots.total == app.pageIconTotal &&
        !iconpages::Moved(spots, static_cast<int>(app.pageIconsParked.size()))) {
        app.pageIconRepairs = 0;
        if (app.pageOptions.iconAlign) QuantizeDesktopIcons(app);
        return;
    }
    // Three in a row without a quiet check between them: something does not stay fixed.
    if (++app.pageIconRepairs > 3 && now - app.pageIconArrangedAt < 5000) return;
    // The shell has taken to arranging the icons again; what the tray menu last chose
    // does not say whether it still does.
    if (spots.arranged) app.autoArrangeKnown = false;
    ApplyIconPages(app);
}

std::wstring MoveSelectedIcons(Application& app, HMONITOR monitor, unsigned page) {
    if (!app.pageOptions.enabled) return L"请先启用桌面页面。";
    if (!monitor || page >= PageCount(app, monitor) || (page != 0 && !CanSwitchPage(app)))
        return L"这个页面现在不能使用。";
    std::vector<iconpages::LiveIcon> live;
    if (!iconpages::ReadLive(live)) return L"读不到桌面图标。";
    if (std::none_of(live.begin(), live.end(), [](const iconpages::LiveIcon& icon) { return icon.selected; })) {
        // Nothing is picked on this page: the icons picked on the page just left are meant.
        // They keep the spots they had there.
        live = std::move(app.pageSelection);
        app.pageSelection.clear();
    }
    const auto taken = iconpages::Take(app.iconPages, live, FenceIconIds(app), DisplayIdentity(app, monitor), page,
        IconScreen().area);
    if (!taken.moved && !taken.kept) return L"请先在桌面上选中要移动的图标。";
    if (taken.changed && !iconpages::Save(app.layoutFile, app.iconPages)) return L"图标页面没有保存。";
    const bool wasArranged = app.autoArrangeKnown ? app.autoArrange : desktop::IconAutoArrange();
    ArrangeDesktopIconsNow(app);
    auto text = L"已把 " + std::to_wstring(taken.moved) + L" 个图标放到第 " + std::to_wstring(page + 1) + L" 页。";
    if (taken.kept) text += L"围栏里的 " + std::to_wstring(taken.kept) + L" 个没有移动。";
    if (taken.moved && wasArranged && !app.autoArrange)
        text += L"已关闭自动排列，否则图标会被拉回当前页。";
    return text;
}

bool DesktopIconView(HWND window) {
    if (!window) return false;
    if (window == desktop::FindIconList()) return true;
    wchar_t name[32]{};
    if (!GetClassNameW(window, name, 32) || lstrcmpW(name, L"SysListView32") != 0) return false;
    const HWND parent = GetParent(window);
    return parent && GetClassNameW(parent, name, 32) && lstrcmpW(name, L"SHELLDLL_DefView") == 0;
}

void CarryIconDrag(Application& app, bool next);

int NoteIconEdge(Application& app, POINT point) {
    const int margin = std::max(MulDiv(32, GetDpiForSystem(), 96), 16);
    const int travel = std::max(std::abs(point.x - app.pageIconDragStart.x),
        std::abs(point.y - app.pageIconDragStart.y));
    if (travel < margin / 2) return 0;
    const auto display = std::find_if(app.topology.displays.begin(), app.topology.displays.end(),
        [&](const desktop::Display& item) {
            return point.x >= item.work.left && point.x < item.work.right &&
                point.y >= item.work.top && point.y < item.work.bottom;
        });
    if (display == app.topology.displays.end()) return 0;
    RECT works[16]{};
    const auto count = std::min(app.topology.displays.size(), static_cast<std::size_t>(16));
    for (std::size_t index = 0; index < count; ++index) works[index] = app.topology.displays[index].work;
    const int edge = iconpages::PageEdge(point, display->work, std::span<const RECT>(works, count), margin);
    if (edge) app.pageDragMonitor = display->handle;
    return edge;
}

void ArmIconDrag(Application& app) {
    if (!app.pageOptions.enabled) {
        app.pageIconDropPending = false;
        return;
    }
    // The press is posted here, and the button can already be up. A drag that was armed still
    // has its drop queued; a press that never found an icon has to stop blocking arrange.
    if (!app.pageLeftHeld) {
        if (!app.pageIconDrag) app.pageIconDropPending = false;
        return;
    }
    if (app.pageIconDrag) return;
    std::vector<iconpages::LiveIcon> live;
    if (!iconpages::ReadLive(live)) {
        app.pageIconDropPending = false;
        return;
    }
    // The shell's grid cell, which is not square. The system metrics report a square one
    // that stops short of the lower part of the label.
    SIZE cell{GetSystemMetrics(SM_CXICONSPACING), GetSystemMetrics(SM_CYICONSPACING)};
    if (const HWND list = desktop::FindIconList()) {
        const LRESULT spacing = SendMessageW(list,LVM_GETITEMSPACING,FALSE,0);
        if (LOWORD(spacing) && HIWORD(spacing)) cell = {LOWORD(spacing),HIWORD(spacing)};
    }
    const int cellWidth = std::max(static_cast<int>(cell.cx),32);
    const int cellHeight = std::max(static_cast<int>(cell.cy),32);
    const iconpages::LiveIcon* hit = nullptr;
    for (const auto& icon : live) {
        if (icon.id.empty()) continue;
        if (app.pageIconDragStart.x >= icon.at.x && app.pageIconDragStart.x < icon.at.x + cellWidth &&
            app.pageIconDragStart.y >= icon.at.y && app.pageIconDragStart.y < icon.at.y + cellHeight) {
            hit = &icon;
            break;
        }
    }
    if (!hit) {
        app.pageIconDropPending = false;
        return;
    }
    const auto fences = FenceIconIds(app);
    const auto blocked = [&](const std::wstring& id) {
        return std::any_of(fences.begin(), fences.end(),
            [&](const std::wstring& fence) { return SameIconId(fence, id); });
    };
    if (blocked(hit->id)) {
        app.pageIconDropPending = false;
        return;
    }
    app.pageCarried.clear();
    const auto add = [&](const iconpages::LiveIcon& icon) {
        if (icon.id.empty() || blocked(icon.id)) return;
        if (std::any_of(app.pageCarried.begin(), app.pageCarried.end(),
                [&](const CarriedIcon& carried) { return SameIconId(carried.id, icon.id); })) return;
        app.pageCarried.push_back({icon.id, icon.at});
    };
    add(*hit);
    if (hit->selected)
        for (const auto& icon : live) if (icon.selected) add(icon);
    app.pageIconDrag = !app.pageCarried.empty();
    if (app.pageIconDrag) app.pageIconAtPress = std::move(live);
    else app.pageIconDropPending = false;
    POINT cursor{};
    if (!app.pageIconDrag || !GetCursorPos(&cursor)) return;
    const int edge = NoteIconEdge(app, cursor);
    if (!edge) app.pageEdgeLatched = false;
    else if (!app.pageEdgeLatched) {
        app.pageEdgeLatched = true;
        CarryIconDrag(app, edge > 0);
    }
}

void CarryIconDrag(Application& app, bool next) {
    if (!app.pageLeftHeld || !app.pageOptions.enabled) return;
    if (!app.pageIconDrag) ArmIconDrag(app);
    if (!app.pageIconDrag || app.pageCarried.empty()) return;
    const HMONITOR monitor = app.pageDragMonitor
        ? app.pageDragMonitor
        : MonitorFromPoint(app.pageIconDragStart, MONITOR_DEFAULTTONEAREST);
    const unsigned count = PageCount(app, monitor);
    const unsigned page = ActivePage(app, monitor);
    if (count < 2 || (next ? page + 1 >= count : page == 0)) return;
    const unsigned target = next ? page + 1 : page - 1;
    // The icons are claimed by the page switch itself.
    SelectDesktopPage(app, monitor, target);
}

void DropIconDrag(Application& app) {
    app.pageIconDrag = false;
    const auto clearDrag = [&] {
        app.pageIconDropPending = false;
        app.pageCarried.clear();
        app.pageIconAtPress.clear();
        app.pageIconCarried = false;
    };
    if (app.pageCarried.empty()) {
        clearDrag();
        return;
    }
    const bool switched = app.pageIconCarried;
    const POINT cursor = app.pageIconDropAt;
    const POINT delta{cursor.x - app.pageIconDragStart.x, cursor.y - app.pageIconDragStart.y};
    const HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    RECT work{};
    if (GetMonitorInfoW(monitor, &info)) work = info.rcWork;
    const auto display = DisplayIdentity(app, monitor);
    const unsigned page = ActivePage(app, monitor);
    const auto screen = IconScreen();
    const auto onScreen = [&](POINT at) {
        return at.x >= screen.area.left && at.x < screen.area.right &&
            at.y >= screen.area.top && at.y < screen.area.bottom;
    };
    std::vector<iconpages::LiveIcon> now;
    iconpages::ReadLive(now);
    const auto liveAt = [&](const std::wstring& id, POINT fallback) {
        for (const auto& icon : now) if (SameIconId(icon.id, id) && onScreen(icon.at)) return icon.at;
        return fallback;
    };
    std::vector<iconpages::LiveIcon> dropped;
    dropped.reserve(app.pageCarried.size());
    const IconLattice lattice = ReadIconLattice();
    // Clamp to the glyph, not just the grid point: the glyph hangs below and to the left of
    // its point, so a point on the work area's edge leaves half the icon behind the taskbar.
    const LONG glyphX = std::max<LONG>(lattice.spacing.x / 2, lattice.margin.x);
    const LONG glyphY = std::max<LONG>(lattice.spacing.y - std::max<LONG>(lattice.spacing.y / 6, 8), 8);
    for (const auto& icon : app.pageCarried) {
        POINT home{icon.origin.x + delta.x, icon.origin.y + delta.y};
        if (!switched) home = liveAt(icon.id, home);
        else if (work.right - work.left >= glyphX && work.bottom - work.top >= glyphY) {
            home.x = std::clamp(home.x, work.left + lattice.margin.x, work.right - (glyphX - lattice.margin.x));
            home.y = std::clamp(home.y, work.top, work.bottom - glyphY);
        }
        if (app.pageOptions.iconAlign) home = GridPoint(app, home, lattice);
        dropped.push_back({icon.id, home, true});
    }
    // Where each icon should stay. On the page the drag started, that is the spot it was picked
    // up from. After a page change, the icons of the page underneath are at their saved homes
    // (the press snapshot still has them parked), and the dragged ones return to where they were.
    std::vector<iconpages::LiveIcon> pressed;
    const auto carried = [&](const std::wstring& id) {
        return std::any_of(app.pageCarried.begin(), app.pageCarried.end(),
            [&](const CarriedIcon& icon) { return SameIconId(icon.id, id); });
    };
    for (const auto& icon : app.pageCarried) pressed.push_back({icon.id, icon.origin, true});
    if (switched || app.pageIconAtPress.empty()) {
        for (const auto& item : app.iconPages) {
            if (item.display != display || item.page != page || carried(item.id) || !onScreen(item.home)) continue;
            pressed.push_back({item.id, item.home, false});
        }
    } else {
        for (const auto& icon : app.pageIconAtPress) {
            if (icon.id.empty() || carried(icon.id) || !onScreen(icon.at)) continue;
            pressed.push_back(icon);
        }
    }
    const auto fences = FenceIconIds(app);
    const auto back = iconpages::SettleDrop(pressed, dropped, now, fences, screen.area,
        lattice.spacing.x, lattice.spacing.y, lattice.origin);
    std::vector<iconpages::LiveIcon> claim;
    bool changed = false;
    std::vector<iconpages::Move> moves;
    for (auto& icon : dropped) {
        for (const auto& item : back) if (SameIconId(item.id, icon.id)) icon.at = item.at;
        claim.push_back(icon);
        bool seen = false;
        POINT at{};
        for (const auto& live : now) if (SameIconId(live.id, icon.id)) { at = live.at; seen = true; break; }
        if (!seen || at.x != icon.at.x || at.y != icon.at.y) moves.push_back({icon.id, icon.at});
    }
    for (const auto& item : back) {
        if (std::any_of(dropped.begin(), dropped.end(),
                [&](const iconpages::LiveIcon& icon) { return SameIconId(icon.id, item.id); })) continue;
        moves.push_back({item.id, item.at});
        if (!display) continue;
        for (auto& saved : app.iconPages) {
            if (!SameIconId(saved.id, item.id) || saved.display != display || saved.page != page) continue;
            if (saved.home.x == item.at.x && saved.home.y == item.at.y) break;
            saved.home = item.at;
            changed = true;
            break;
        }
    }
    if (display && iconpages::Claim(app.iconPages, claim, fences, display, page)) changed = true;
    if (changed) iconpages::Save(app.layoutFile, app.iconPages);
    if (!moves.empty()) {
        HoldIconPositions(app);
        iconpages::MoveTo(moves);
        app.pageIconArrangedAt = GetTickCount64();
        if (app.tray) QueueIconSettle(app, moves);
        else ReleaseIconPositions(app);
    }
    clearDrag();
    // A drop the fence would hide is not where the icon was meant to go.
    ClearIconsFromFences(app);
}

void OnIconDrag(Application& app, int action) {
    if (action == iconDragArm) ArmIconDrag(app);
    else if (action == iconDragNext) CarryIconDrag(app, true);
    else if (action == iconDragPrev) CarryIconDrag(app, false);
    else if (action == iconDragDrop) DropIconDrag(app);
}

Application* pageInput = nullptr;

bool DesktopSurface(const Application& app, HWND window, bool fences) {
    const HWND root = GetAncestor(window,GA_ROOT);
    DWORD process = 0;
    GetWindowThreadProcessId(root,&process);
    if (fences && app.settingsOpen && process == GetCurrentProcessId()) return true;
    if (fences && std::any_of(app.fences.begin(),app.fences.end(),
        [root](const auto& fence) { return fence->window == root; })) return true;
    wchar_t name[64]{};
    GetClassNameW(root,name,64);
    return root == app.desktopHost || window == GetShellWindow() ||
        lstrcmpW(name,L"Progman") == 0 || lstrcmpW(name,L"WorkerW") == 0 ||
        lstrcmpW(name,L"DesktopWindowXamlSource") == 0;
}

void RequestPageStep(Application& app, HMONITOR monitor, bool next) {
    PostMessageW(app.tray,switchDesktopPage,next ? 1 : 0,reinterpret_cast<LPARAM>(monitor));
}

LRESULT CALLBACK PageMouse(int code, WPARAM message, LPARAM parameter) {
    auto* app = pageInput;
    if (code == HC_ACTION && app) {
        const auto& mouse = *reinterpret_cast<const MSLLHOOKSTRUCT*>(parameter);
        if (message == WM_LBUTTONDOWN) {
            app->pageLeftHeld = true;
            app->pageSwallowLeftUp = false;
        }
        if (message == WM_RBUTTONDOWN) {
            app->pageRightHeld = true;
            app->pageSwallowRightUp = false;
        }
        if (message == WM_LBUTTONUP) app->pageLeftHeld = false;
        if (message == WM_RBUTTONUP) app->pageRightHeld = false;
        if (message == WM_LBUTTONDOWN && app->pageOptions.enabled && !app->pageRightHeld &&
            !app->pageIconDropPending && DesktopIconView(WindowFromPoint(mouse.pt))) {
            app->pageEdgeLatched = false;
            app->pageIconDrag = false;
            app->pageIconCarried = false;
            app->pageIconDragStart = mouse.pt;
            // Arrange would otherwise adopt the shell's drag, or pull the icon home mid-drag.
            app->pageIconDropPending = true;
            PostMessageW(app->tray, iconDragNotice, iconDragArm, 0);
        }
        if (message == WM_MOUSEMOVE && app->pageIconDrag && app->pageLeftHeld && !app->pageRightHeld &&
            !app->pageChordActive && app->pageOptions.enabled) {
            const int edge = NoteIconEdge(*app, mouse.pt);
            if (!edge) app->pageEdgeLatched = false;
            else if (!app->pageEdgeLatched) {
                app->pageEdgeLatched = true;
                PostMessageW(app->tray, iconDragNotice, edge > 0 ? iconDragNext : iconDragPrev, 0);
            }
        }
        if (message == WM_LBUTTONUP && (app->pageIconDrag || app->pageIconCarried)) {
            app->pageIconDrag = false;
            app->pageIconDropPending = true;
            app->pageIconDropAt = mouse.pt;
            PostMessageW(app->tray, iconDragNotice, iconDragDrop, 0);
        }
        if (app->desktopPickerOpen || app->snapshotsOpen) {
            app->pageChordActive = false;
            app->pageChordUsed = false;
            app->pageSwallowLeftUp = false;
            app->pageSwallowRightUp = false;
            return CallNextHookEx(nullptr,code,message,parameter);
        }
        if (message == WM_MOUSEWHEEL && app->pageOptions.wheel && (GetAsyncKeyState(VK_MENU) & 0x8000) &&
            DesktopSurface(*app,WindowFromPoint(mouse.pt),true)) {
            RequestPageStep(*app,MonitorFromPoint(mouse.pt,MONITOR_DEFAULTTONEAREST),
                static_cast<short>(HIWORD(mouse.mouseData)) < 0);
            return 1;
        }
        if ((message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) && app->pageOptions.chordDrag &&
            app->pageLeftHeld && app->pageRightHeld) {
            // The second button arrives after Windows has already started a caption drag.
            // Ask the window under the cursor to drop that capture before measuring the gesture.
            const HWND under = WindowFromPoint(mouse.pt);
            if (DesktopSurface(*app,under,true)) {
                app->pageDragMonitor = MonitorFromPoint(mouse.pt,MONITOR_DEFAULTTONEAREST);
                app->pageDragStart = mouse.pt;
                app->pageChordActive = true;
                app->pageChordUsed = true;
                if (message == WM_LBUTTONDOWN) app->pageSwallowLeftUp = true;
                else app->pageSwallowRightUp = true;
                PostMessageW(under,WM_CANCELMODE,0,0);
                return 1;
            }
        }
        if (message == WM_MOUSEMOVE && app->pageChordActive && app->pageLeftHeld && app->pageRightHeld) {
            const int horizontal = mouse.pt.x - app->pageDragStart.x;
            const int vertical = mouse.pt.y - app->pageDragStart.y;
            const int threshold = MulDiv(64,GetDpiForSystem(),96);
            if (std::abs(horizontal) >= threshold && std::abs(horizontal) > std::abs(vertical)) {
                RequestPageStep(*app,app->pageDragMonitor,horizontal < 0);
                app->pageChordActive = false;
            }
            // Returning nonzero would prevent the cursor from moving. The next relative
            // mouse event would then start at the old position instead of accumulating.
        }
        if ((message == WM_LBUTTONUP || message == WM_RBUTTONUP) && app->pageChordUsed) {
            app->pageChordActive = false;
            const bool swallow = message == WM_LBUTTONUP ? app->pageSwallowLeftUp : app->pageSwallowRightUp;
            if (message == WM_LBUTTONUP) app->pageSwallowLeftUp = false;
            else app->pageSwallowRightUp = false;
            if (!app->pageLeftHeld && !app->pageRightHeld) app->pageChordUsed = false;
            if (swallow) return 1;
        }
    }
    return CallNextHookEx(nullptr,code,message,parameter);
}

LRESULT CALLBACK PageKeyboard(int code, WPARAM message, LPARAM parameter) {
    auto* app = pageInput;
    if (code == HC_ACTION && app && !app->desktopPickerOpen && !app->snapshotsOpen &&
        (message == WM_SYSKEYDOWN || message == WM_KEYDOWN)) {
        const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(parameter);
        POINT cursor{};
        GetCursorPos(&cursor);
        if ((key.flags & LLKHF_ALTDOWN) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
            !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && (key.vkCode == VK_LEFT || key.vkCode == VK_RIGHT) &&
            (DesktopSurface(*app,GetForegroundWindow(),true) || DesktopSurface(*app,WindowFromPoint(cursor),true))) {
            RequestPageStep(*app,CursorMonitor(),key.vkCode == VK_RIGHT);
            return 1;
        }
    }
    return CallNextHookEx(nullptr,code,message,parameter);
}

void UpdatePageInput(Application& app) {
    if (app.previousPageRegistered) UnregisterHotKey(app.tray,previousPageHotkey);
    if (app.nextPageRegistered) UnregisterHotKey(app.tray,nextPageHotkey);
    app.previousPageRegistered = app.nextPageRegistered = false;
    if (app.pageMouseHook) UnhookWindowsHookEx(app.pageMouseHook);
    if (app.pageKeyboardHook) UnhookWindowsHookEx(app.pageKeyboardHook);
    app.pageMouseHook = app.pageKeyboardHook = nullptr;
    app.pageChordActive = false;
    app.pageChordUsed = false;
    app.pageSwallowLeftUp = false;
    app.pageSwallowRightUp = false;
    app.pageIconDrag = false;
    app.pageIconDropPending = false;
    app.pageEdgeLatched = false;
    app.pageLeftHeld = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    app.pageRightHeld = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    pageInput = &app;
    if (!app.pageOptions.enabled) return;
    if (app.pageOptions.keyboard) {
        app.previousPageRegistered = RegisterHotKey(app.tray,previousPageHotkey,MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,VK_PRIOR) != FALSE;
        app.nextPageRegistered = RegisterHotKey(app.tray,nextPageHotkey,MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,VK_NEXT) != FALSE;
    }
    app.pageMouseHook = SetWindowsHookExW(WH_MOUSE_LL,PageMouse,app.instance,0);
    if (app.pageOptions.keyboard)
        app.pageKeyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL,PageKeyboard,app.instance,0);
}

void TogglePeek(Application& app) {
    app.peeking = !app.peeking;
    if (app.peeking) {
        app.previousForeground = GetForegroundWindow();
    }
    for (const auto& fence : app.fences) {
        if (!IsSelectedFence(*fence) || !IsOnCurrentPage(*fence)) {
            continue;
        }
        if (app.peeking && (IsIconic(fence->window) || !IsWindowVisible(fence->window))) {
            ShowWindow(fence->window, SW_SHOWNOACTIVATE);
        }
        SetPeekLevel(fence->window, app.peeking);
        if (!app.peeking && app.fencesHidden) {
            ShowWindow(fence->window, SW_HIDE);
        }
        UpdateFade(*fence, app.peeking);
    }
    if (!app.peeking) {
        SyncDesktop(app);
        const HWND foreground = GetForegroundWindow();
        const bool focusOnFence = std::any_of(app.fences.begin(), app.fences.end(),
            [foreground](const auto& fence) { return fence->window == foreground; });
        if (focusOnFence && IsWindow(app.previousForeground)) {
            SetForegroundWindow(app.previousForeground);
        }
    }
}

void ToggleVisibility(Application& app) {
    if (!app.fencesHidden && !app.trayReady && !app.peekShortcut.Registered()) {
        MessageBoxW(app.fences.front()->window, L"托盘和 Peek 热键均不可用，暂时无法隐藏围栏。",
                    L"DeskFences", MB_ICONINFORMATION);
        return;
    }
    if (app.peeking) {
        TogglePeek(app);
    }
    app.fencesHidden = !app.fencesHidden;
    RefreshVisibleFences(app);
}

unsigned LowestFreeFenceNumber(const Application& app) {
    std::vector<unsigned char> used(std::max<std::size_t>(app.fences.size() + 2, 2));
    const auto claim = [&](std::wstring_view text) {
        std::size_t end = text.size();
        while (end && (text[end - 1] == L' ' || text[end - 1] == L'\t')) --end;
        std::size_t start = end;
        while (start && text[start - 1] >= L'0' && text[start - 1] <= L'9') --start;
        if (start == end || !start || text[start - 1] != L' ') return;
        unsigned value = 0;
        for (std::size_t index = start; index < end; ++index) {
            if (value > 100000) return;
            value = value * 10 + static_cast<unsigned>(text[index] - L'0');
        }
        if (!value || value > 100000) return;
        if (value >= used.size()) used.resize(value + 1);
        used[value] = 1;
    };
    for (const auto& fence : app.fences) {
        claim(fence->title);
        claim(fence->appearance.name);
    }
    for (unsigned number = 1; number < used.size(); ++number)
        if (!used[number]) return number;
    return static_cast<unsigned>(used.size());
}

Fence* CreateFence(Application& app, const layout::FenceState* saved, int showCommand,
                   const Fence* neighbor = nullptr, bool loadPortal = true) {
    auto fence = std::make_unique<Fence>(app);
    if (saved) {
        fence->type = saved->type;
        fence->tabGroup = saved->tabGroup;
        fence->activeTab = saved->activeTab;
        fence->tabOrder = saved->tabOrder;
        fence->desktopPage = saved->desktopPage;
        fence->mirroredPages = saved->mirroredPages;
        fence->placements = saved->placements;
        if (!saved->managedFolder.empty() && fence->type == layout::FenceType::Files) {
            const auto key = std::filesystem::path(saved->managedFolder).filename();
            fence->managedFolder = app.layoutFile.parent_path()/(app.layoutFile.stem().native()+L"-files")/key;
        }
    }
    const auto number = LowestFreeFenceNumber(app);
    fence->title = TodoFence(*fence) ? L"DeskFences · 待办 " + std::to_wstring(number) :
        L"DeskFences · 围栏 " + std::to_wstring(number);
    if (saved) fence->rolledUp = saved->rolledUp;
    if (saved && !TodoFence(*fence) && !saved->folder.empty()) {
        fence->portalRoot = std::filesystem::path(saved->folder).lexically_normal();
        if (fence->portalRoot.has_relative_path() && !fence->portalRoot.has_filename()) {
            fence->portalRoot = fence->portalRoot.parent_path();
        }
        if (!saved->portalFolder.empty()) {
            auto current = std::filesystem::path(saved->portalFolder).lexically_normal();
            const auto root = fence->portalRoot.lexically_normal().wstring();
            if (current.wstring().starts_with(root)) fence->listing.folder = std::move(current);
        }
        fence->title = L"DeskFences · 文件夹门户 " + std::to_wstring(number);
    }
    const bool onDesktop = app.desktopMode;
    fence->appearance = saved ? saved->appearance : layout::DeskBoxAppearance();
    fence->useDesktopIcons = fence->portalRoot.empty() && fence->managedFolder.empty() && !TodoFence(*fence);
    fence->window = CreateWindowExW(
        onDesktop ? WS_EX_TOOLWINDOW : 0, fenceClass, fence->title.c_str(), WS_THICKFRAME | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 460, 300, nullptr, nullptr, app.instance, fence.get());
    if (!fence->window) {
        return nullptr;
    }
    GetWindowRect(fence->window, &fence->preferredBounds);
    if (saved) {
        std::optional<layout::DisplayPlacement> previous;
        if (!fence->placements.empty()) previous = fence->placements.back();
        const auto placed = desktop::ResolvePlacement(app.topology, fence->placements,
            {saved->bounds, saved->desktopPage}, previous);
        fence->preferredBounds = placed.bounds;
        fence->desktopPage = placed.page;
        if (!TodoFence(*fence)) {
            for (const auto& original : saved->paths) {
                auto path = original;
                if (!saved->managedFolder.empty() && std::filesystem::path(path).parent_path() == saved->managedFolder)
                    path = (fence->managedFolder/std::filesystem::path(path).filename()).native();
                if (!fence->managedFolder.empty() && std::filesystem::path(path).parent_path() == fence->managedFolder &&
                    GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES &&
                    (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)) continue;
                if (desktop::HiddenShellFolder(app.layoutFile, path)) {
                    fence->shelvedItems.push_back(path);
                    continue;
                }
                const auto row = SendMessageW(fence->list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(path.c_str()));
                if (row < 0) {
                    DestroyWindow(fence->window);
                    return nullptr;
                }
                SendMessageW(fence->list, LB_SETITEMDATA, row, fence->nextReference++);
            }
            fence->desktopItems.insert(saved->desktopItems.begin(), saved->desktopItems.end());
        }
    } else if (neighbor) {
        RECT previous = layout::FitToDisplay(neighbor->preferredBounds);
        OffsetRect(&previous, 32, 32);
        fence->preferredBounds = layout::FitToDisplay(previous);
        fence->desktopPage = ActivePage(app, FenceMonitor(*fence));
    }
    if (!fence->managedFolder.empty()) {
        std::error_code error;
        std::filesystem::directory_iterator item(fence->managedFolder,error),end;
        while (!error && item != end) {
            const auto path = item->path().native();
            if (SendMessageW(fence->list,LB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(path.c_str())) == LB_ERR) {
                const auto row = SendMessageW(fence->list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(path.c_str()));
                if (row >= 0) SendMessageW(fence->list,LB_SETITEMDATA,row,fence->nextReference++);
            }
            item.increment(error);
        }
    }
    if (!ApplyFenceAppearance(*fence, saved ? saved->appearance : layout::DeskBoxAppearance())) {
        DestroyWindow(fence->window);
        return nullptr;
    }
    if (!TodoFence(*fence) && fence->appearance.sortBy != layout::SortBy::None) SortFence(*fence);
    RestoreScroll(*fence, saved ? saved->scrollRow : 0);
    if (saved && !fence->portalRoot.empty()) fence->resumeScroll = saved->scrollRow;
    if (const auto* known = desktop::FindPlacement(app.topology, fence->placements)) {
        desktop::RememberPlacement(fence->placements, *known);
    } else {
        RecordFencePlacement(*fence);
    }
    PositionFence(*fence, fence->preferredBounds);
    if (fence->rolledUp) WarmItemIcons(*fence);
    Fence& created = *fence;
    app.fences.push_back(std::move(fence));
    if (TodoFence(created)) EnsureTodoView(created);
    WatchManagedFiles(created);
    ++app.nextNumber;
    SetPeekLevel(created.window, app.peeking);
    if (!app.peeking && onDesktop && showCommand != SW_HIDE) {
        showCommand = SW_SHOWNOACTIVATE;
    }
    const bool show = IsSelectedFence(created) && IsOnCurrentPage(created) && (!app.fencesHidden || app.peeking);
    const bool restoreWindow = saved && (saved->minimized || saved->maximized);
    const int restored = !saved ? showCommand : saved->minimized ? SW_SHOWMINNOACTIVE :
        saved->maximized ? SW_SHOWMAXIMIZED : showCommand;
    if (show && onDesktop && !app.peeking && showCommand != SW_HIDE && !restoreWindow) {
        ShowFenceAtDesktopDepth(created);
    } else {
        ShowWindow(created.window, show ? restored : SW_HIDE);
    }
    UpdateFade(created, app.peeking);
    UpdateTitle(created);
    SyncDesktop(app);
    if (loadPortal && !created.portalRoot.empty()) {
        const auto folder = created.listing.folder.empty() ? created.portalRoot : created.listing.folder;
        LoadPortal(created, folder, created.resumeScroll ? Navigation::Resume : Navigation::Visit);
    }
    return &created;
}

std::vector<Fence*> GroupMembers(Application& app, std::uint32_t group) {
    std::vector<Fence*> members;
    if (group != 0) {
        for (const auto& fence : app.fences) {
            if (fence->tabGroup == group) {
                members.push_back(fence.get());
            }
        }
    }
    std::stable_sort(members.begin(), members.end(), [](const auto* left, const auto* right) {
        return left->tabOrder < right->tabOrder;
    });
    return members;
}

void RepairGroup(Application& app, std::uint32_t group) {
    const auto members = GroupMembers(app, group);
    if (members.size() == 1) {
        members.front()->tabGroup = 0;
        members.front()->activeTab = false;
        members.front()->tabOrder = 0;
    } else if (!members.empty() && std::none_of(members.begin(), members.end(),
                   [](const Fence* fence) { return fence->activeTab; })) {
        members.front()->activeTab = true;
    }
    for (std::size_t index = 0; index < members.size(); ++index) {
        members[index]->tabOrder = static_cast<std::uint32_t>(index);
    }
}

std::wstring TabLabel(const Fence& fence) {
    constexpr std::wstring_view prefix = L"DeskFences · ";
    return fence.appearance.name.empty() ? fence.title.substr(prefix.size()) : fence.appearance.name;
}

void RefreshTabBars(Application& app) {
    for (const auto& fence : app.fences) {
        const auto members = GroupMembers(app, fence->tabGroup);
        const bool needsTabs = members.size() > 1 && fence->activeTab;
        if (!needsTabs && fence->tabs) {
            DestroyWindow(fence->tabs);
            fence->tabs = nullptr;
        }
        if (needsTabs && !fence->tabs) {
            fence->tabs = CreateWindowExW(0, WC_TABCONTROLW, nullptr,
                WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | TCS_SINGLELINE | TCS_BUTTONS | TCS_FLATBUTTONS | TCS_OWNERDRAWFIXED,
                0, 0, 0, 0, fence->window, nullptr, app.instance, nullptr);
            if (fence->tabs) {
                SendMessageW(fence->tabs, WM_SETFONT,
                    reinterpret_cast<WPARAM>(fence->bodyFont ? fence->bodyFont : GetStockObject(DEFAULT_GUI_FONT)), FALSE);
                TrackFadeChild(*fence, fence->tabs);
            }
        }
        if (fence->tabs) {
            TabCtrl_DeleteAllItems(fence->tabs);
            int active = 0;
            for (std::size_t index = 0; index < members.size(); ++index) {
                auto text = TabLabel(*members[index]);
                TCITEMW item{};
                item.mask = TCIF_TEXT;
                item.pszText = text.data();
                TabCtrl_InsertItem(fence->tabs, static_cast<int>(index), &item);
                if (members[index] == fence.get()) {
                    active = static_cast<int>(index);
                }
            }
            TabCtrl_SetCurSel(fence->tabs, active);
            ShowWindow(fence->tabs, Collapsed(*fence) ? SW_HIDE : SW_SHOWNA);
        }
        if (fence->tabActions) {
            EnableMenuItem(fence->tabActions, detachTabId, MF_BYCOMMAND |
                           (fence->tabGroup ? MF_ENABLED : MF_GRAYED));
            EnableMenuItem(fence->tabActions, moveTabLeftId, MF_BYCOMMAND |
                           (fence->tabGroup && fence->tabOrder > 0 ? MF_ENABLED : MF_GRAYED));
            EnableMenuItem(fence->tabActions, moveTabRightId, MF_BYCOMMAND |
                           (fence->tabGroup && fence->tabOrder + 1 < members.size() ? MF_ENABLED : MF_GRAYED));
        }
        ResizeFenceChildren(*fence);
    }
}

void MoveTab(Fence& fence, int direction) {
    const auto members = GroupMembers(fence.app, fence.tabGroup);
    const auto destination = static_cast<int>(fence.tabOrder) + direction;
    if (!fence.activeTab || destination < 0 || static_cast<std::size_t>(destination) >= members.size()) {
        return;
    }
    std::swap(fence.tabOrder, members[destination]->tabOrder);
    RefreshTabBars(fence.app);
    SaveChanges(fence);
}

void RefreshTabVisibility(Application& app) {
    RefreshTabBars(app);
    RefreshVisibleFences(app);
}

void SelectTab(Fence& current, std::size_t index) {
    const auto members = GroupMembers(current.app, current.tabGroup);
    if (!current.activeTab || index >= members.size() || members[index] == &current) {
        return;
    }
    auto& selected = *members[index];
    current.activeTab = false;
    selected.activeTab = true;
    selected.firstGridRow = current.firstGridRow;
    selected.rolledUp = current.rolledUp;
    ShowWindow(selected.list, Collapsed(selected) || selected.appearance.hideItems || TodoFence(selected) ? SW_HIDE : SW_SHOWNA);
    if (Collapsed(selected)) WarmItemIcons(selected);
    RefreshTabVisibility(current.app);
    SaveChanges(selected);
    if (IsWindowVisible(selected.window) && !desktop::HostedOnDesktop(selected.window))
        SetForegroundWindow(selected.window);
}

void DetachTab(Fence& fence) {
    if (!fence.tabGroup) {
        return;
    }
    const auto group = std::exchange(fence.tabGroup, 0);
    fence.activeTab = false;
    fence.tabOrder = 0;
    OffsetRect(&fence.preferredBounds, 32, 32);
    fence.preferredBounds = layout::FitToDisplay(fence.preferredBounds);
    RecordFencePlacement(fence);
    RepairGroup(fence.app, group);
    PositionFence(fence, fence.preferredBounds);
    RefreshTabVisibility(fence.app);
    SaveChanges(fence);
}

void GroupWith(Fence& source, Fence& destination) {
    auto& app = source.app;
    if (destination.tabGroup == 0) {
        std::uint32_t group = 1;
        while (std::any_of(app.fences.begin(), app.fences.end(), [group](const auto& fence) {
            return fence->tabGroup == group;
        })) {
            ++group;
        }
        destination.tabGroup = group;
    }
    source.tabOrder = static_cast<std::uint32_t>(GroupMembers(app, destination.tabGroup).size());
    const auto previous = std::exchange(source.tabGroup, destination.tabGroup);
    for (auto* member : GroupMembers(app, source.tabGroup)) {
        member->activeTab = member == &source;
    }
    source.preferredBounds = destination.preferredBounds;
    source.desktopPage = destination.desktopPage;
    source.mirroredPages = destination.mirroredPages;
    source.placements = destination.placements;
    SharePlacement(source);
    source.rolledUp = false;
    ShowWindow(source.list, SW_SHOWNA);
    RepairGroup(app, previous);
    PositionFence(source, source.preferredBounds);
    RefreshTabVisibility(app);
    SaveChanges(source);
    if (!desktop::HostedOnDesktop(source.window)) SetForegroundWindow(source.window);
}

bool CanGroupWith(const Fence& source, const Fence& target) {
    return &source != &target && IsSelectedFence(target) && IsOnCurrentPage(target) &&
           (!source.tabGroup || source.tabGroup != target.tabGroup);
}

Fence* MergeTargetAtCursor(Fence& source) {
    if (!(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
        return nullptr;
    }
    POINT cursor{};
    if (!GetCursorPos(&cursor)) {
        return nullptr;
    }
    for (HWND window = GetTopWindow(nullptr); window; window = GetWindow(window, GW_HWNDNEXT)) {
        for (const auto& fence : source.app.fences) {
            if (fence->window == window && CanGroupWith(source, *fence) &&
                IsWindowVisible(window) && !IsIconic(window)) {
                RECT bounds{};
                if (GetWindowRect(window, &bounds) && PtInRect(&bounds, cursor)) {
                    return fence.get();
                }
            }
        }
    }
    return nullptr;
}

void PreviewMerge(Fence& fence, const Fence* target) {
    const HWND window = target ? target->window : nullptr;
    if (window != fence.mergeTarget) {
        fence.mergeTarget = window;
        fence.mergeHint = target ? L" · 松开合并到 " + TabLabel(*target) : std::wstring{};
        UpdateTitle(fence);
    }
}

void UpdateTabDestinations(const Fence& source) {
    const HMENU menu = source.tabDestinations;
    for (int index = GetMenuItemCount(menu) - 1; index >= 0; --index) {
        DeleteMenu(menu, static_cast<UINT>(index), MF_BYPOSITION);
    }
    for (std::size_t index = 0; index < source.app.fences.size(); ++index) {
        const auto& fence = *source.app.fences[index];
        if (CanGroupWith(source, fence)) {
            auto label = TabLabel(fence);
            if (fence.tabGroup) {
                label += L" 的标签组";
            }
            AppendMenuW(menu, MF_STRING, firstTabDestinationId + index, label.c_str());
        }
    }
    if (GetMenuItemCount(menu) == 0) {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"请先创建另一个围栏");
    }
}

std::filesystem::path DesktopFolder(REFKNOWNFOLDERID id) {
    PWSTR value = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &value))) path = value;
    CoTaskMemFree(value);
    return path;
}

bool OnDesktop(const std::filesystem::path& path, const std::filesystem::path& desktop,
               const std::filesystem::path& publicDesktop) {
    const auto parent = path.lexically_normal().parent_path().native();
    const auto matches = [&](const std::filesystem::path& folder) {
        return !folder.empty() && CompareStringOrdinal(parent.c_str(), -1,
            folder.lexically_normal().c_str(), -1, TRUE) == CSTR_EQUAL;
    };
    return path.is_absolute() && (matches(desktop) || matches(publicDesktop));
}

// Explorer rebuilds the desktop icon view when the folder changes. A delete
// notification drops the icon without touching the file; a create notification
// puts it back. The file stays in the desktop folder, so search still finds it.
void NotifyDesktopIcon(const std::wstring& path, bool show) {
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    const bool directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const LONG event = show ? (directory ? SHCNE_MKDIR : SHCNE_CREATE) :
                              (directory ? SHCNE_RMDIR : SHCNE_DELETE);
    SHChangeNotify(event, SHCNF_PATHW | SHCNF_FLUSH, path.c_str(), nullptr);
}

void SyncDesktopIcons(Application& app, bool force = true, bool closing = false) {
    if (!force && (app.movingFiles || app.suppressedDesktopItems.empty())) return;
    const auto view = desktop::FindIconList();
    const auto count = view ? SendMessageW(view, LVM_GETITEMCOUNT, 0, 0) : -1;
    if (!force && view == app.desktopIconList && count == app.desktopIconCount) return;

    std::set<std::wstring> desired;
    if (!closing) {
        const auto desktop = DesktopFolder(FOLDERID_Desktop);
        const auto publicDesktop = DesktopFolder(FOLDERID_PublicDesktop);
        for (const auto& fence : app.fences) {
            for (const auto& path : fence->desktopItems) {
                if (OnDesktop(path, desktop, publicDesktop)) desired.insert(path);
            }
        }
    }
    for (const auto& path : app.suppressedDesktopItems) {
        if (!desired.contains(path)) NotifyDesktopIcon(path, true);
    }
    if (view) {
        for (const auto& path : desired) NotifyDesktopIcon(path, false);
    }
    app.suppressedDesktopItems = std::move(desired);
    app.desktopIconList = view;
    app.desktopIconCount = view ? SendMessageW(view, LVM_GETITEMCOUNT, 0, 0) : -1;
    if (force && app.tray) {
        if (app.suppressedDesktopItems.empty()) KillTimer(app.tray, desktopIconsTimer);
        else SetTimer(app.tray, desktopIconsTimer, 750, nullptr);
    }
}

void RetargetReferences(Application& app,const files::MoveResult& moved) {
    for (const auto& [source,target] : moved.relocated) {
        for (const auto& fence : app.fences) {
            if (!fence->portalRoot.empty()) continue;
            const auto row = SendMessageW(fence->list,LB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(source.c_str()));
            if (row == LB_ERR) continue;
            SendMessageW(fence->list,LB_DELETESTRING,row,0);
            if (source.parent_path() != fence->managedFolder) {
                const auto added = SendMessageW(fence->list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(target.c_str()));
                if (added >= 0) SendMessageW(fence->list,LB_SETITEMDATA,added,fence->nextReference++);
            }
            fence->desktopItems.erase(source.native());
            fence->itemInfo.erase(source.native());
            if (fence->appearance.sortBy != layout::SortBy::None) SortFence(*fence);
            InvalidateRect(fence->list,nullptr,FALSE);
        }
    }
}

HWND PromptOwner(const Fence& fence) {
    return fence.app.tray && IsWindow(fence.app.tray) ? fence.app.tray : nullptr;
}

void RepaintDesktopArea(HWND parent, const RECT& screen) {
    if (!parent || !IsWindow(parent)) return;
    RECT local = screen;
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&local), 2);
    InflateRect(&local, 8, 8);
    RedrawWindow(parent, &local, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    if (const HWND host = GetParent(parent))
        RedrawWindow(host, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (!GetClassNameW(child, name, 32) || lstrcmpW(name, L"SysListView32")) continue;
        RECT icons = screen;
        MapWindowPoints(nullptr, child, reinterpret_cast<POINT*>(&icons), 2);
        InflateRect(&icons, 8, 8);
        InvalidateRect(child, &icons, TRUE);
    }
}

bool DestroyFenceWindow(Fence& fence) {
    fence.closing = true;
    const HWND window = fence.window;
    if (!IsWindow(window)) return true;
    RECT screen{};
    const bool hasRect = GetWindowRect(window, &screen) != FALSE;
    const HWND parent = GetParent(window);
    const int width = hasRect ? screen.right - screen.left : 0;
    const int height = hasRect ? screen.bottom - screen.top : 0;
    // Show Desktop keeps these windows parented to the icon view, and that view
    // does not erase a child after it is destroyed. Hide and repaint the hole first.
    desktop::SetHideAllowed(window, true);
    if (parent) {
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
        if (hasRect) RepaintDesktopArea(parent, screen);
    }
    if (DestroyWindow(window)) {
        if (parent && hasRect) RepaintDesktopArea(parent, screen);
        return true;
    }
    fence.closing = false;
    desktop::SetHideAllowed(window, false);
    if (parent && hasRect) {
        POINT origin{screen.left, screen.top};
        ScreenToClient(parent, &origin);
        SetWindowPos(window, nullptr, origin.x, origin.y, std::max(1, width), std::max(1, height),
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return false;
}

void DeleteFence(Fence& fence) {
    auto& app = fence.app;
    if (app.settingsOpen || app.movingFiles) return;
    const HWND prompt = PromptOwner(fence);
    if (MessageBoxW(prompt, L"解散这个围栏？围栏文件将移回桌面，引用的原文件保留在原位置。",
                    L"DeskFences", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION | MB_TOPMOST) != IDYES) {
        return;
    }
    if (!fence.managedFolder.empty()) {
        std::error_code error;
        const bool exists = std::filesystem::exists(fence.managedFolder, error) && !error;
        error.clear();
        if (exists) {
            files::Paths contents;
            for (std::filesystem::directory_iterator item(fence.managedFolder,error),end;
                 !error && item != end; item.increment(error)) contents.push_back(item->path());
            if (error) {
                MessageBoxW(prompt, L"无法读取围栏文件夹，围栏已保留。", L"DeskFences", MB_ICONWARNING | MB_TOPMOST);
                return;
            }
            PWSTR desktop = nullptr;
            if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop,0,nullptr,&desktop))) return;
            app.movingFiles = true;
            const auto moved = files::Move(fence.window,contents,desktop);
            app.movingFiles = false;
            CoTaskMemFree(desktop);
            RetargetReferences(app,moved);
            if (!moved.complete) {
                SaveChanges(fence);
                MessageBoxW(prompt,L"部分文件尚未移回桌面，围栏已保留。",L"解散围栏",MB_ICONINFORMATION | MB_TOPMOST);
                return;
            }
            std::filesystem::remove(fence.managedFolder,error);
        }
    }
    if (!SaveLayout(app, &fence)) {
        MessageBoxW(prompt, L"无法保存布局，请重试。", L"DeskFences", MB_ICONWARNING | MB_TOPMOST);
        return;
    }
    const auto entry = std::find_if(app.fences.begin(), app.fences.end(),
                                    [&fence](const auto& item) { return item.get() == &fence; });
    const auto group = fence.tabGroup;
    if (!DestroyFenceWindow(fence)) {
        SaveLayout(app);
        MessageBoxW(prompt, L"暂时无法关闭这个围栏。", L"DeskFences", MB_ICONWARNING | MB_TOPMOST);
        return;
    }
    app.fences.erase(entry);
    SyncDesktopIcons(app);
    if (group) {
        RepairGroup(app, group);
        RefreshTabVisibility(app);
    }
}

bool AddReference(Fence& fence, const std::wstring& path) {
    if (SendMessageW(fence.list, LB_GETCOUNT, 0, 0) >= static_cast<LRESULT>(layout::maxReferences)) {
        return false;
    }
    const auto value = reinterpret_cast<LPARAM>(path.c_str());
    if (SendMessageW(fence.list, LB_FINDSTRINGEXACT, -1, value) != LB_ERR) return false;
    const auto row = SendMessageW(fence.list, LB_ADDSTRING, 0, value);
    if (row < 0) return false;
    SendMessageW(fence.list, LB_SETITEMDATA, row, fence.nextReference++);
    return true;
}

void RefreshShellFolders(Application& app) {
    for (const auto& fence : app.fences) {
        if (!fence->list || !fence->portalRoot.empty() || TodoFence(*fence)) continue;
        bool changed = false;
        for (LRESULT index = SendMessageW(fence->list, LB_GETCOUNT, 0, 0) - 1; index >= 0; --index) {
            auto path = ReadItem(fence->list, index);
            if (!path || !desktop::HiddenShellFolder(app.layoutFile, *path)) continue;
            if (std::find(fence->shelvedItems.begin(), fence->shelvedItems.end(), *path) == fence->shelvedItems.end())
                fence->shelvedItems.push_back(*path);
            SendMessageW(fence->list, LB_DELETESTRING, index, 0);
            changed = true;
        }
        std::vector<std::wstring> still;
        for (const auto& path : fence->shelvedItems) {
            if (desktop::HiddenShellFolder(app.layoutFile, path)) {
                still.push_back(path);
                continue;
            }
            changed |= AddReference(*fence, path);
        }
        fence->shelvedItems = std::move(still);
        if (!changed) continue;
        if (fence->appearance.sortBy != layout::SortBy::None) SortFence(*fence);
        if (GridView(fence->appearance)) {
            fence->firstGridRow = std::min(fence->firstGridRow, MeasureGrid(*fence).LastStart());
        }
        InvalidateRect(fence->list, nullptr, TRUE);
    }
}

void WatchManagedFiles(Fence& fence) {
    if (fence.managedFolder.empty() || fence.managedWatch) return;
    const auto notification = FindFirstChangeNotificationW(fence.managedFolder.c_str(),FALSE,
        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
    if (notification == INVALID_HANDLE_VALUE) return;
    fence.managedWatch = portal::Subscribe(portal::Notification(notification),fence.window,
        managedFilesChanged,fence.app.nextWatchToken++);
}

void RefreshManagedFiles(Fence& fence) {
    if (fence.managedFolder.empty() || fence.app.movingFiles) return;
    fence.managedWatch.reset();
    WatchManagedFiles(fence);
    bool changed = false;
    for (LRESULT index = SendMessageW(fence.list,LB_GETCOUNT,0,0)-1; index >= 0; --index) {
        const auto path = ReadItem(fence.list,index);
        if (!path || std::filesystem::path(*path).parent_path() != fence.managedFolder) continue;
        if (GetFileAttributesW(path->c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            SendMessageW(fence.list,LB_DELETESTRING,index,0);
            changed = true;
        }
    }
    std::error_code error;
    std::filesystem::directory_iterator item(fence.managedFolder,error),end;
    while (!error && item != end) {
        changed |= AddReference(fence,item->path().native());
        item.increment(error);
    }
    if (changed) {
        if (fence.appearance.sortBy != layout::SortBy::None) SortFence(fence);
        SaveChanges(fence);
        InvalidateRect(fence.list,nullptr,FALSE);
        UpdateSidePane(fence);
        if (Collapsed(fence)) WarmItemIcons(fence);
    }
}

bool EnsureFolder(Fence& fence) {
    if (!fence.managedFolder.empty()) return true;
    GUID id{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,name,40)) return false;
    auto label = TabLabel(fence);
    for (auto& character : label)
        if (std::wstring_view(L"\\/:*?\"<>|").find(character) != std::wstring_view::npos) character = L'_';
    fence.managedFolder = fence.app.layoutFile.parent_path()/
        (fence.app.layoutFile.stem().native()+L"-files")/(label + L" " + name);
    if (!SaveChanges(fence)) { fence.managedFolder.clear(); return false; }
    return true;
}

bool ImportFiles(Fence& fence, const files::Paths& sources, bool reference) {
    if (fence.app.movingFiles) return false;
    if (reference) {
        bool added = false;
        for (const auto& path : sources) {
            const auto shortcut = fence_shell::MakeDesktopShortcut(path);
            added |= AddReference(fence, (shortcut.empty() ? path : shortcut).native());
            if (!shortcut.empty()) fence.desktopItems.insert(shortcut.native());
        }
        if (added) {
            RefreshShellFolders(fence.app);
            if (fence.appearance.sortBy != layout::SortBy::None) SortFence(fence);
            SaveChanges(fence);
            SyncDesktopIcons(fence.app);
            PlaceFenceIcons(fence);
        }
        return added;
    }
    if (SendMessageW(fence.list,LB_GETCOUNT,0,0) + sources.size() > layout::maxReferences) {
        MessageBoxW(fence.window,L"围栏项目数量已达到上限。",L"移动文件",MB_ICONINFORMATION);
        return false;
    }
    if (!EnsureFolder(fence)) return false;
    fence.app.movingFiles = true;
    const auto moved = files::Move(fence.window,sources,fence.managedFolder);
    fence.app.movingFiles = false;
    RetargetReferences(fence.app,moved);
    for (const auto& path : moved.arrived) AddReference(fence,path.native());
    SyncDesktopIcons(fence.app);
    RefreshFenceFolder(fence);
    if (fence.appearance.sortBy != layout::SortBy::None) SortFence(fence);
    SaveChanges(fence);
    WatchManagedFiles(fence);
    if (!moved.complete) MessageBoxW(fence.window,L"部分文件未移动成功。已完成的文件保存在围栏文件夹中。",L"移动文件",MB_ICONINFORMATION);
    return moved.complete;
}

bool ImportFiles(Fence& fence, const files::Paths& sources, files::DropMode mode) {
    if (mode != files::DropMode::Desktop)
        return ImportFiles(fence, sources, mode == files::DropMode::Reference);
    if (fence.app.movingFiles) return false;
    const auto desktop = DesktopFolder(FOLDERID_Desktop);
    const auto publicDesktop = DesktopFolder(FOLDERID_PublicDesktop);
    if (desktop.empty()) return false;
    if (SendMessageW(fence.list, LB_GETCOUNT, 0, 0) + sources.size() > layout::maxReferences) {
        MessageBoxW(fence.window, L"围栏项目数量已达到上限。", L"添加桌面文件", MB_ICONINFORMATION);
        return false;
    }

    files::Paths arrived, toMove;
    for (const auto& path : sources) {
        if (OnDesktop(path, desktop, publicDesktop)) arrived.push_back(path.lexically_normal());
        else toMove.push_back(path);
    }
    files::MoveResult moved;
    moved.complete = true;
    if (!toMove.empty()) {
        fence.app.movingFiles = true;
        moved = files::Move(fence.window, toMove, desktop);
        fence.app.movingFiles = false;
        RetargetReferences(fence.app, moved);
        arrived.insert(arrived.end(), moved.arrived.begin(), moved.arrived.end());
    }
    bool complete = moved.complete;
    for (const auto& path : arrived) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) { complete = false; continue; }
        AddReference(fence, path.native());
        const auto row = SendMessageW(fence.list, LB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(path.c_str()));
        if (const auto actual = ReadItem(fence.list,row)) fence.desktopItems.insert(*actual);
        else complete = false;
    }
    RefreshShellFolders(fence.app);
    if (fence.appearance.sortBy != layout::SortBy::None) SortFence(fence);
    const bool saved = SaveChanges(fence);
    if (saved) SyncDesktopIcons(fence.app);
    PlaceFenceIcons(fence);
    InvalidateRect(fence.list, nullptr, FALSE);
    if (!complete) MessageBoxW(fence.window, L"部分文件未能显示在围栏，已完成的文件仍在桌面文件夹中。",
        L"显示在围栏", MB_ICONINFORMATION);
    return saved && complete;
}

void DragFenceItems(Fence& fence) {
    auto& app = fence.app;
    if (app.fileDragSource || app.movingFiles) return;
    std::vector<std::wstring> paths;
    std::vector<PCIDLIST_ABSOLUTE> ids;
    for (const auto index : selection::Indices(fence.list)) {
        std::optional<std::wstring> path;
        if (fence.portalRoot.empty()) path = ReadItem(fence.list,index);
        else if (const auto* entry = PortalEntry(fence,index)) path = (fence.listing.folder / entry->name).native();
        PIDLIST_ABSOLUTE id = nullptr;
        if (path && SUCCEEDED(SHParseDisplayName(path->c_str(),nullptr,&id,0,nullptr))) {
            paths.push_back(std::move(*path));
            ids.push_back(id);
        }
    }
    if (ids.empty()) return;
    IShellItemArray* items = nullptr;
    const auto result = SHCreateShellItemArrayFromIDLists(static_cast<UINT>(ids.size()),ids.data(),&items);
    for (const auto id : ids) CoTaskMemFree(const_cast<ITEMIDLIST*>(id));
    if (FAILED(result)) return;
    IDataObject* data = nullptr;
    const auto bound = items->BindToHandler(nullptr,BHID_DataObject,IID_PPV_ARGS(&data));
    items->Release();
    if (FAILED(bound)) return;

    const HWND source = fence.window;
    app.fileDragSource = source;
    DWORD effect = DROPEFFECT_NONE;
    // A file that lives in the desktop folder cannot be dropped on the desktop: Explorer stops on
    // "源文件名和目标文件名相同". Releasing it there takes it out of the fence instead, and brings
    // its icon back. That goes for every desktop file in the fence, however it was added; one
    // the fence hid the icon of is only the common case.
    const auto desktopFolder = DesktopFolder(FOLDERID_Desktop);
    const auto publicFolder = DesktopFolder(FOLDERID_PublicDesktop);
    const bool shownOnDesktop = !paths.empty() && std::all_of(paths.begin(), paths.end(),
        [&](const std::wstring& path) { return OnDesktop(path, desktopFolder, publicFolder); });
    struct ReleaseSource : IDropSource {
        ULONG refs = 1;
        bool released = false;
        virtual ~ReleaseSource() = default;
        static bool OverDesktop(HWND window) {
            return window && (window == desktop::FindIconList() || desktop::IsShellDesktop(window) ||
                desktop::IsShellDesktop(GetParent(window)));
        }
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (!out) return E_POINTER;
            if (id == IID_IUnknown || id == IID_IDropSource) {
                *out = this;
                AddRef();
                return S_OK;
            }
            *out = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG left = --refs;
            if (!left) delete this;
            return left;
        }
        HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD buttons) override {
            if (escape) return DRAGDROP_S_CANCEL;
            if (buttons & MK_LBUTTON) return S_OK;
            // Only the spot where the button is released counts. Passing over the desktop on the
            // way to another folder must still move the file.
            POINT cursor{};
            released = GetCursorPos(&cursor) && OverDesktop(WindowFromPoint(cursor));
            return released ? DRAGDROP_S_CANCEL : DRAGDROP_S_DROP;
        }
        HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
    };
    auto* release = shownOnDesktop ? new ReleaseSource : nullptr;
    const DWORD allowed = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    const auto dropped = SHDoDragDrop(fence.list, data, release, allowed, &effect);
    const bool putBack = release && release->released;
    if (release) release->Release();
    app.fileDragSource = nullptr;
    data->Release();

    // Resolve the fence again because the native drag loop can dispatch window messages.
    const auto live = std::find_if(app.fences.begin(),app.fences.end(),[source](const auto& item) {
        return item->window == source;
    });
    if (live == app.fences.end()) return;
    auto& current = **live;
    if (putBack) {
        bool changed = false;
        for (const auto& path : paths) {
            const auto index = SendMessageW(current.list, LB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(path.c_str()));
            if (index == LB_ERR) continue;
            current.desktopItems.erase(path);
            current.itemInfo.erase(path);
            SendMessageW(current.list, LB_DELETESTRING, index, 0);
            changed = true;
        }
        if (changed) {
            SaveChanges(current);
            SyncDesktopIcons(app);
            PlaceFenceIcons(current);
            InvalidateRect(current.list, nullptr, FALSE);
            UpdateSidePane(current);
        }
        return;
    }
    if (dropped != DRAGDROP_S_DROP || !(effect & DROPEFFECT_MOVE)) return;
    if (!current.portalRoot.empty()) {
        LoadPortal(current,current.listing.folder,Navigation::Refresh);
        return;
    }
    POINT cursor{};
    const HWND desktopList = desktop::FindIconList();
    const bool onDesktop = desktopList && GetCursorPos(&cursor) && WindowFromPoint(cursor) == desktopList;
    bool changed = false;
    for (const auto& path : paths) {
        const auto index = SendMessageW(current.list,LB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(path.c_str()));
        if (index == LB_ERR) continue;
        const bool stillExists = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (stillExists && !(onDesktop && current.desktopItems.contains(path))) continue;
        current.desktopItems.erase(path);
        current.itemInfo.erase(path);
        SendMessageW(current.list,LB_DELETESTRING,index,0);
        changed = true;
    }
    if (changed) {
        SaveChanges(current);
        SyncDesktopIcons(app);
        InvalidateRect(current.list,nullptr,FALSE);
        UpdateSidePane(current);
    }
}

struct ItemRename {
    Fence* fence = nullptr;
    std::wstring path;
};

INT_PTR CALLBACK RenameItemProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* state = reinterpret_cast<ItemRename*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        SetWindowTextW(dialog, L"重命名");
        const auto name = std::filesystem::path(state->path).filename().wstring();
        SetDlgItemTextW(dialog, 841, name.c_str());
        const auto dot = name.find_last_of(L'.');
        SendDlgItemMessageW(dialog, 841, EM_SETSEL, 0,
            dot == name.npos || dot == 0 ? -1 : static_cast<LPARAM>(dot));
        SetFocus(GetDlgItem(dialog, 841));
        return FALSE;
    }
    auto* state = reinterpret_cast<ItemRename*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!state || !state->fence || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (LOWORD(wParam) != IDOK) return FALSE;
    wchar_t name[260]{};
    GetDlgItemTextW(dialog, 841, name, static_cast<int>(std::size(name)));
    const std::wstring nextName = name;
    if (nextName.empty() || nextName == L"." || nextName == L".." ||
        nextName.find_first_of(L"<>:\"/\\|?*") != nextName.npos ||
        nextName.back() == L'.' || nextName.back() == L' ') {
        SetDlgItemTextW(dialog, 842, L"名称无效。");
        return TRUE;
    }
    const auto source = std::filesystem::path(state->path);
    const auto target = source.parent_path() / nextName;
    if (target == source) { EndDialog(dialog, IDOK); return TRUE; }
    if (!MoveFileW(source.c_str(), target.c_str())) {
        SetDlgItemTextW(dialog, 842, L"无法重命名，文件可能正在使用。");
        return TRUE;
    }
    auto& fence = *state->fence;
    if (fence.portalRoot.empty()) {
        const auto index = SendMessageW(fence.list, LB_FINDSTRINGEXACT, -1,
            reinterpret_cast<LPARAM>(state->path.c_str()));
        if (index != LB_ERR) {
            SendMessageW(fence.list, LB_DELETESTRING, index, 0);
            const auto row = SendMessageW(fence.list, LB_INSERTSTRING, index,
                reinterpret_cast<LPARAM>(target.c_str()));
            if (row >= 0) {
                SendMessageW(fence.list, LB_SETITEMDATA, row, fence.nextReference++);
                SendMessageW(fence.list, LB_SETCURSEL, row, 0);
            }
        }
        if (fence.desktopItems.erase(state->path)) fence.desktopItems.insert(target.native());
        fence.itemInfo.erase(state->path);
        if (fence.appearance.sortBy != layout::SortBy::None) SortFence(fence);
        SaveChanges(fence);
        SyncDesktopIcons(fence.app);
    } else {
        LoadPortal(fence, fence.listing.folder, Navigation::Refresh);
    }
    EndDialog(dialog, IDOK);
    return TRUE;
}

void RenameFenceItem(Fence& fence) {
    const auto index = SendMessageW(fence.list, LB_GETCARETINDEX, 0, 0);
    std::optional<std::wstring> path;
    if (index >= 0) {
        if (fence.portalRoot.empty()) path = ReadItem(fence.list, index);
        else if (const auto* entry = PortalEntry(fence, index)) path = (fence.listing.folder / entry->name).native();
    }
    if (!path || GetFileAttributesW(path->c_str()) == INVALID_FILE_ATTRIBUTES) return;
    ItemRename state{&fence, *path};
    fence.app.appearanceOpen = true;
    ui::ShowDialog(fence.app.instance, MAKEINTRESOURCEW(840), fence.window, RenameItemProc,
        reinterpret_cast<LPARAM>(&state));
    fence.app.appearanceOpen = false;
}

void DeleteFenceItems(Fence& fence) {
    std::wstring packed;
    std::vector<std::wstring> paths;
    for (const auto index : selection::Indices(fence.list)) {
        std::optional<std::wstring> path;
        if (fence.portalRoot.empty()) path = ReadItem(fence.list, index);
        else if (const auto* entry = PortalEntry(fence, index)) path = (fence.listing.folder / entry->name).native();
        if (!path) continue;
        paths.push_back(*path);
    }
    if (paths.empty()) return;
    // A fence holds references; its files stay where they are. Delete takes the item out of the
    // fence, and an icon the fence had hidden comes back on the desktop. A portal shows the
    // contents of a folder, so there Delete is the file's own.
    if (fence.portalRoot.empty()) {
        for (const auto& path : paths) RemoveFenceItem(fence, path);
        SaveChanges(fence);
        SyncDesktopIcons(fence.app, true);
        InvalidateRect(fence.list, nullptr, FALSE);
        UpdateSidePane(fence);
        return;
    }
    for (const auto& path : paths) {
        packed.append(path);
        packed.push_back(L'\0');
    }
    packed.push_back(L'\0');
    SHFILEOPSTRUCTW operation{};
    operation.hwnd = fence.window;
    operation.wFunc = FO_DELETE;
    operation.pFrom = packed.c_str();
    operation.fFlags = FOF_ALLOWUNDO;
    if (SHFileOperationW(&operation) != 0 || operation.fAnyOperationsAborted) return;
    LoadPortal(fence, fence.listing.folder, Navigation::Refresh);
}

void RemoveFenceItem(Fence& fence, const std::wstring& path) {
    const auto index = SendMessageW(fence.list, LB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(path.c_str()));
    if (index != LB_ERR) SendMessageW(fence.list, LB_DELETESTRING, index, 0);
    fence.desktopItems.erase(path);
    fence.itemInfo.erase(path);
}

// A file shown in a fence still lives on the desktop. Once no included plan sends it there,
// drop it from the fence so its icon comes back. A plan that now points elsewhere moves it
// when the caller organizes afterwards. The file itself is not deleted.
int ReleaseUnmatchedItems(Application& app) {
    if (!app.organizerEnabled) return 0;
    const auto desktop = DesktopFolder(FOLDERID_Desktop);
    const auto publicDesktop = DesktopFolder(FOLDERID_PublicDesktop);
    struct Release { Fence* fence; std::wstring path; };
    std::vector<Release> leaving;
    for (const auto& fence : app.fences) {
        if (fence->desktopItems.empty()) continue;
        for (const auto& path : fence->desktopItems) {
            if (!OnDesktop(path, desktop, publicDesktop)) continue;
            // Plans match the icon's display name ("Emacs"), not the file name ("Emacs.lnk").
            SHFILEINFOW info{};
            const bool named = SHGetFileInfoW(path.c_str(), FILE_ATTRIBUTE_NORMAL, &info, sizeof(info),
                SHGFI_DISPLAYNAME | SHGFI_USEFILEATTRIBUTES) != 0 && info.szDisplayName[0];
            desktop::Item item{named ? info.szDisplayName : std::filesystem::path(path).filename().wstring(),
                path, true};
            const auto plan = std::find_if(app.organizingPlans.begin(), app.organizingPlans.end(),
                [&](const organizer::Plan& candidate) {
                    if (!candidate.included || !candidate.Matches(item)) return false;
                    return !fence->managedFolder.empty() &&
                        fence->managedFolder.filename() == candidate.destination.filename();
                });
            if (plan == app.organizingPlans.end()) leaving.push_back({fence.get(), path});
        }
    }
    bool changed = false;
    for (const auto& item : leaving) {
        RemoveFenceItem(*item.fence, item.path);
        if (item.fence->appearance.sortBy != layout::SortBy::None) SortFence(*item.fence);
        InvalidateRect(item.fence->list, nullptr, FALSE);
        UpdateSidePane(*item.fence);
        changed = true;
    }
    if (!changed) return 0;
    SaveChanges(*app.fences.front());
    SyncDesktopIcons(app);
    for (const auto& fence : app.fences) PlaceFenceIcons(*fence);
    return static_cast<int>(leaving.size());
}

bool OrganizeItem(Application& app, const desktop::Item& item, bool automatic) {
    if (app.suppressedDesktopItems.contains(item.reference)) return false;
    for (const auto& fence : app.fences) {
        if (fence->desktopItems.contains(item.reference)) return false;
    }
    const auto desktop = DesktopFolder(FOLDERID_Desktop);
    const auto publicDesktop = DesktopFolder(FOLDERID_PublicDesktop);
    const auto source = std::filesystem::path(item.reference);
    if (!OnDesktop(source, desktop, publicDesktop)) return false;
    for (const auto& plan : app.organizingPlans) {
        if (!plan.included || (automatic && !plan.automatic) || !plan.Matches(item)) continue;
        const auto target = std::find_if(app.fences.begin(),app.fences.end(),[&](const auto& fence) {
            return !fence->managedFolder.empty() && fence->managedFolder.filename() == plan.destination.filename();
        });
        if (target == app.fences.end()) continue;
        return ImportFiles(**target,{source},plan.mode);
    }
    return false;
}

void RecordOpen(Fence& fence, const std::wstring& path) {
    const auto existing = fence.opened.find(path);
    if (existing != fence.opened.end()) {
        if (existing->second < UINT32_MAX) ++existing->second;
    } else if (fence.opened.size() < 2048) {
        fence.opened.emplace(path, 1);
    }
}

bool AddDroppedPaths(Fence& fence, HDROP drop) {
    files::Paths paths;
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT index = 0; index < count; ++index) {
        const UINT length = DragQueryFileW(drop, index, nullptr, 0);
        if (length == 0) {
            continue;
        }
        std::wstring path(length + 1, L'\0');
        if (DragQueryFileW(drop, index, path.data(), length + 1) == 0) {
            continue;
        }
        path.resize(length);
        paths.emplace_back(std::move(path));
    }
    DWORD keys = 0;
    if (GetKeyState(VK_MENU) & 0x8000) keys |= files::altModifier;
    if (GetKeyState(VK_CONTROL) & 0x8000) keys |= MK_CONTROL;
    return !paths.empty() && ImportFiles(fence, paths, files::ModeForKeys(keys));
}

void SetRuleAvailability(Application& app, bool available) {
    app.ruleUnavailable = !available;
    for (const auto& fence : app.fences) {
        UpdateTitle(*fence);
    }
}

void ScheduleRuleRead(Application& app, UINT delay) {
    if (!SetTimer(app.tray, ruleDebounceTimer, delay, nullptr)) {
        SetRuleAvailability(app, false);
    }
}

bool WatchActive(const Application& app) {
    return std::any_of(app.ruleWatches.begin(), app.ruleWatches.end(), [](ULONG value) { return value != 0; });
}

void UpdateRuleMonitoring(Application& app, bool rediscover = false) {
    if (app.tray) {
        KillTimer(app.tray, ruleDebounceTimer);
        KillTimer(app.tray, ruleReadTimer);
    }
    app.ruleRead.reset();
    app.ruleBaseline = {};
    app.ruleDirty = false;
    if (rediscover) {
        desktop::Unwatch(app.ruleWatches);
    }
    const bool hasRules = app.organizerEnabled && std::any_of(app.organizingPlans.begin(), app.organizingPlans.end(),
        [](const auto& plan) { return plan.included && plan.automatic; });
    const bool watchDesktop = hasRules;
    if (!watchDesktop) {
        desktop::Unwatch(app.ruleWatches);
        SetRuleAvailability(app, true);
        return;
    }
    if (!WatchActive(app) && app.tray) {
        app.ruleWatches = desktop::Watch(app.tray, desktopFilesChanged);
    }
    SetRuleAvailability(app, !hasRules || WatchActive(app));
    if (hasRules && WatchActive(app)) {
        ScheduleRuleRead(app, 1);
    }
}

bool RestoreLayout(Application& app, const layout::State& target) {
    const auto current = CaptureLayout(app);
    if (!current || !snapshots::SaveRecovery(app.layoutFile, *current)) {
        return false;
    }

    const auto previousPages = app.pageOptions;
    auto previous = std::exchange(app.fences, {});
    const auto previousNumber = std::exchange(app.nextNumber, 1);
    bool ready = true;
    for (const auto& saved : target) {
        if (!CreateFence(app, &saved, SW_HIDE, nullptr, false)) {
            ready = false;
            break;
        }
    }
    if (!ready || !SaveLayout(app)) {
        for (const auto& fence : app.fences) DestroyWindow(fence->window);
        app.fences = std::move(previous);
        app.nextNumber = previousNumber;
        app.pageOptions = previousPages;
        pages::Save(app.layoutFile,previousPages);
        return false;
    }

    for (const auto& fence : previous) DestroyWindow(fence->window);
    SyncDesktopIcons(app);
    app.iconCache.Clear();
    RefreshTabBars(app);
    RefreshVisibleFences(app);
    UpdateRuleMonitoring(app);
    for (const auto& fence : app.fences) {
        if (!fence->portalRoot.empty()) {
            LoadPortal(*fence, fence->portalRoot);
        }
    }
    return true;
}

void SaveDailySnapshot(Application& app) {
    if (!app.snapshotDaily || app.savingSnapshot) return;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t name[40]{};
    swprintf_s(name, L"每日 %04u-%02u-%02u", now.wYear, now.wMonth, now.wDay);
    if (const auto state = CaptureLayout(app)) {
        app.savingSnapshot = true;
        snapshots::SaveAutomatic(app.layoutFile, *state, name);
        app.savingSnapshot = false;
    }
}

void ReloadSnapshotAutomation(Application& app) {
    const auto automation = snapshots::LoadAutomation(app.layoutFile);
    app.snapshotDaily = automation.daily;
    app.snapshotOnChange = automation.onChange;
    if (!app.tray) return;
    if (automation.daily) {
        SetTimer(app.tray, snapshotDailyTimer, 60 * 60 * 1000, nullptr);
        SaveDailySnapshot(app);
    } else {
        KillTimer(app.tray, snapshotDailyTimer);
    }
}

void OpenSnapshots(Application& app, HWND owner) {
    if (app.snapshotsOpen || app.appearanceOpen || app.desktopPickerOpen || app.pluginsOpen || app.peekSettingsOpen) {
        return;
    }
    app.snapshotsOpen = true;
    auto target = snapshots::OpenManager(app.instance, owner, app.layoutFile,
                                         [&app] { return CaptureLayout(app); });
    if (target && app.settingsOpen) {
        app.pendingRestore = std::move(target);
        PostMessageW(owner, WM_CLOSE, 0, 0);
    } else if (target && !RestoreLayout(app, *target)) {
        MessageBoxW(owner, L"恢复失败。当前布局已保留，请检查存储位置后重试。",
                    L"布局快照", MB_ICONWARNING);
    }
    app.snapshotsOpen = false;
    ReloadSnapshotAutomation(app);
}

void OpenPlugins(Application& app, HWND owner) {
    if (app.pluginsOpen || app.snapshotsOpen || app.appearanceOpen || app.desktopPickerOpen || app.peekSettingsOpen) return;
    app.pluginsOpen = true;
    plugins::OpenManager(app.instance, owner, app.layoutFile, [&app](const plugins::SearchVisitor& visit) {
        for (const auto& fence : app.fences) {
            const auto title = TabLabel(*fence);
            if (!fence->portalRoot.empty()) {
                for (const auto& entry : fence->listing.entries) {
                    const auto path = fence->listing.folder / entry.name;
                    if (!visit(entry.name, path.native(), title)) return;
                }
                continue;
            }
            const auto count = SendMessageW(fence->list, LB_GETCOUNT, 0, 0);
            for (LRESULT index = 0; index < count; ++index) {
                if (const auto path = ReadItem(fence->list, index)) {
                    if (!visit(plugins::SearchName(*path), *path, title)) return;
                }
            }
        }
    }, [&app] { ReleaseTodoPlugins(app); }, [&app] {
        if (app.tray) PostMessageW(app.tray, todoReloadId, 0, 0);
    }, [&app] { UnloadTodoPlugins(app); });
    app.pluginsOpen = false;
}

void UnloadTodoPlugins(Application& app) {
    for (const auto& fence : app.fences) {
        if (fence->todoPluginView && fence->todoPlugin && fence->todoPlugin->destroy)
            fence->todoPlugin->destroy(std::exchange(fence->todoPluginView, nullptr));
        if (fence->todoPluginModule) FreeLibrary(std::exchange(fence->todoPluginModule, nullptr));
        fence->todoPlugin = nullptr;
    }
}

void ReleaseTodoPlugins(Application& app) {
    UnloadTodoPlugins(app);
    for (const auto& fence : app.fences)
        if (TodoFence(*fence) && !Collapsed(*fence) && !fence->appearance.hideItems) EnsureTodoView(*fence);
    if (app.tray) PostMessageW(app.tray, desktopSync, 0, 0);
}

void OpenPeekSettings(Application& app, HWND owner) {
    if (app.peekSettingsOpen || app.pluginsOpen || app.snapshotsOpen || app.appearanceOpen || app.desktopPickerOpen) return;
    app.peekSettingsOpen = true;
    if (peek::EditShortcut(app.instance, owner, app.peekShortcut, app.layoutFile)) {
        const auto label = peek::MenuLabel(app.peekShortcut);
        for (const auto& fence : app.fences) {
            ModifyMenuW(fence->actions, peekId, MF_BYCOMMAND | MF_STRING, peekId, label.c_str());
        }
    }
    app.peekSettingsOpen = false;
}

void OpenAppearance(Fence& fence) {
    auto& app = fence.app;
    if (app.appearanceOpen || app.snapshotsOpen || app.pluginsOpen || app.peekSettingsOpen) return;
    app.appearanceOpen = true;
    const auto previous = fence.appearance;
    const auto choice = appearance::Edit(app.instance, fence.window, previous);
    if (choice) {
        if (!ApplyFenceAppearance(fence, *choice)) {
            MessageBoxW(fence.window, L"无法应用外观，请重试。", L"围栏外观", MB_ICONWARNING);
        } else {
            if (!SaveChanges(fence)) ApplyFenceAppearance(fence, previous);
            RefreshTabBars(app);
        }
    }
    app.appearanceOpen = false;
}

void MoveFenceToDisplay(Fence& fence, HMONITOR monitor) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return;
    const auto area = info.rcWork;
    const LONG width = std::min(fence.preferredBounds.right - fence.preferredBounds.left, area.right - area.left);
    const LONG height = std::min(fence.preferredBounds.bottom - fence.preferredBounds.top, area.bottom - area.top);
    const LONG left = area.left + (area.right - area.left - width) / 2;
    const LONG top = area.top + (area.bottom - area.top - height) / 2;
    const auto previous = fence.preferredBounds;
    const auto page = fence.desktopPage;
    fence.preferredBounds = {left, top, left + width, top + height};
    fence.desktopPage = ActivePage(fence.app, monitor);
    SharePlacement(fence);
    if (!SaveChanges(fence)) {
        fence.preferredBounds = previous;
        fence.desktopPage = page;
        SharePlacement(fence);
    }
    RefreshTabVisibility(fence.app);
    PositionFence(fence, fence.preferredBounds);
}

void OpenDesktopPages(Fence& fence, HWND owner) {
    auto& app = fence.app;
    pages::Editor editor{app.pageOptions,app.layoutFile,{},0,{},{},{},{},{},{},{},{},{}};
    for (const auto& display : app.topology.displays) {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(display.handle,&info)) continue;
        if (display.handle == FenceMonitor(fence)) editor.selected = editor.displays.size();
        const auto name = L"显示器 " + std::to_wstring(editor.displays.size() + 1) + L"  ·  " +
            std::to_wstring(info.rcMonitor.right - info.rcMonitor.left) + L" × " +
            std::to_wstring(info.rcMonitor.bottom - info.rcMonitor.top);
        editor.displays.push_back({display.handle,name});
    }
    editor.current = [&app](HMONITOR monitor) { return ActivePage(app,monitor); };
    editor.count = [&app](HMONITOR monitor) { return PageCount(app,monitor); };
    editor.resize = [&app](HMONITOR monitor,unsigned count) {
        const auto previous = app.pageOptions;
        auto choice = previous;
        choice.counts[DisplayIdentity(app,monitor)] = count;
        if (!pages::Save(app.layoutFile,choice)) return false;
        const auto layout = CaptureLayout(app);
        app.pageOptions = std::move(choice);
        for (const auto& item : app.fences) {
            if (FenceMonitor(*item) == monitor && item->desktopPage >= count) {
                item->desktopPage = count - 1;
                std::erase_if(item->mirroredPages, [count](std::uint32_t page) { return page >= count; });
                SharePlacement(*item);
            } else {
                const auto before = item->mirroredPages.size();
                std::erase_if(item->mirroredPages, [count](std::uint32_t page) { return page >= count; });
                if (item->mirroredPages.size() != before) SharePlacement(*item);
            }
        }
        if (!SaveChanges(*app.fences.front())) {
            app.pageOptions = previous;
            pages::Save(app.layoutFile,previous);
            if (layout) for (std::size_t index = 0; index < app.fences.size(); ++index) {
                app.fences[index]->desktopPage = (*layout)[index].desktopPage;
                app.fences[index]->mirroredPages = (*layout)[index].mirroredPages;
                app.fences[index]->placements = (*layout)[index].placements;
            }
            return false;
        }
        SetActivePage(app,monitor,std::min(ActivePage(app,monitor),count - 1));
        RefreshVisibleFences(app);
        return true;
    };
    editor.select = [&app](HMONITOR monitor,unsigned page) { SelectDesktopPage(app,monitor,page); };
    editor.move = [&fence,&app](HMONITOR monitor,unsigned page) {
        if (FenceMonitor(fence) != monitor) MoveFenceToDisplay(fence,monitor);
        if (FenceMonitor(fence) == monitor) SendMessageW(fence.window,WM_COMMAND,firstMovePageId + page,0);
        SelectDesktopPage(app,monitor,fence.desktopPage);
    };
    editor.create = [&app](HMONITOR monitor,unsigned page) {
        SelectDesktopPage(app,monitor,page);
        CreateFenceFromTray(app,monitor);
    };
    editor.moveIcons = [&app](HMONITOR monitor,unsigned page) {
        return MoveSelectedIcons(app,monitor,page);
    };
    editor.changed = [&app, aligned = app.pageOptions.iconAlign]() mutable {
        UpdatePageInput(app);
        RefreshVisibleFences(app);
        ApplyIconPages(app);
        if (app.pageOptions.iconAlign == aligned) return;
        aligned = app.pageOptions.iconAlign;
        ApplyIconAlign(app);
    };
    editor.dissolve = [&app,&fence,owner] {
        app.pendingDissolve=fence.window;
        PostMessageW(owner,WM_CLOSE,0,0);
    };
    editor.status = (!app.previousPageRegistered || !app.nextPageRegistered) && app.pageOptions.keyboard
        ? L"Ctrl + Alt + PageUp / PageDown 已被其他程序占用。可使用 Alt + 方向键或 Alt + 滚轮。"
        : L"Ctrl + Alt + PageUp / PageDown 切换鼠标所在屏幕，设置窗口打开时也可使用。";
    app.pageEditor = &editor;
    pages::Open(app.instance,owner,editor);
    app.pageEditor = nullptr;
}

void OpenSettings(Fence& fence) {
    auto& app = fence.app;
    if (app.settingsOpen || app.appearanceOpen || app.pluginsOpen || app.snapshotsOpen || app.desktopPickerOpen) return;
    app.settingsOpen = true;
    settings::Context context;
    context.rulesAvailable = fence.portalRoot.empty();
    context.layoutFile = app.layoutFile;
    context.flush = [&app] { return SaveLayout(app); };
    context.open = [&fence,&app](int page, HWND host) {
        if (page == 0) OpenAppearance(fence);
        if (page == 1) SendMessageW(fence.window,WM_COMMAND,desktopImportId,0);
        if (page == 2) OpenSnapshots(app,host);
        if (page == 3) OpenPlugins(app,host);
        if (page == 4) OpenPeekSettings(app,host);
        if (page == 5) OpenDesktopPages(fence,host);
        if (page == 6) {
            std::vector<organizer::Destination> destinations;
            for (const auto& item : app.fences) {
                if (item->portalRoot.empty() && EnsureFolder(*item)) destinations.push_back({TabLabel(*item),item->managedFolder});
            }
            organizer::Open(app.instance,host,app.layoutFile,destinations,[&app] {
                app.organizingPlans = organizer::Load(app.layoutFile);
                app.organizerEnabled = organizer::Enabled(app.layoutFile);
                UpdateRuleMonitoring(app);
                // A rule that no longer matches should let the file back onto the desktop.
                ReleaseUnmatchedItems(app);
            },[&app](const desktop::Catalog& catalog) {
                ReleaseUnmatchedItems(app);
                unsigned count = 0;
                for (const auto& item : catalog.items) count += OrganizeItem(app,item,false) ? 1 : 0;
                return count;
            });
        }
        if (page == 7) {
            const auto previous = fence.appearance;
            if (const auto choice = appearance::EditItems(app.instance,host,previous)) {
                if (ApplyFenceAppearance(fence,*choice) && !SaveChanges(fence)) ApplyFenceAppearance(fence,previous);
            }
        }
        if (page == 8) {
            presets::Open(app.instance,host,app.layoutFile,fence.appearance,[&fence](layout::Appearance style) {
                const auto previous = fence.appearance;
                if (!ApplyFenceAppearance(fence,std::move(style))) return false;
                if (SaveChanges(fence)) return true;
                ApplyFenceAppearance(fence,previous);
                return false;
            });
        }
        if (page == 9) themes::Edit(app.instance,host,app.layoutFile);
    };
    settings::Open(app.instance,fence.window,std::move(context));
    app.settingsOpen = false;
    SyncDesktop(app);
    if (const auto target = std::exchange(app.pendingDissolve,nullptr)) {
        if (IsWindow(target)) SendMessageW(target,WM_COMMAND,deleteId,0);
        return;
    }
    if (app.pendingRestore) {
        const auto target = std::move(*app.pendingRestore);
        app.pendingRestore.reset();
        if (!RestoreLayout(app,target)) MessageBoxW(app.tray,L"无法恢复布局，当前布局已保留。",L"布局快照",MB_ICONWARNING);
    }
}

void ApplyNewDesktopFiles(Application& app, const desktop::Catalog& catalog) {
    if (!app.organizerEnabled) return;
    ReleaseUnmatchedItems(app);
    for (const auto* item : app.ruleBaseline.FindNewFiles(catalog)) OrganizeItem(app,*item,true);
}

void HandleRuleTimer(Application& app, WPARAM timer) {
    if (timer == ruleDebounceTimer) {
        KillTimer(app.tray, ruleDebounceTimer);
        if (!WatchActive(app) || app.ruleRead) {
            return;
        }
        app.ruleDirty = false;
        app.ruleRead = desktop::StartCatalog();
        if (!app.ruleRead) {
            ScheduleRuleRead(app, 600);
        } else if (!SetTimer(app.tray, ruleReadTimer, 125, nullptr)) {
            app.ruleRead.reset();
            SetRuleAvailability(app, false);
        }
    } else if (app.ruleRead && app.ruleRead->ready.load(std::memory_order_acquire)) {
        KillTimer(app.tray, ruleReadTimer);
        const auto catalog = std::move(app.ruleRead);
        const bool complete = SUCCEEDED(catalog->result) && !catalog->limited;
        if (complete && app.organizeAllPending) {
            app.organizeAllPending = false;
            app.organizingPlans = organizer::Load(app.layoutFile);
            app.organizerEnabled = organizer::Enabled(app.layoutFile);
            // Items already inside a fence are skipped by OrganizeItem. Release the ones no
            // current plan still claims, so they show on the desktop again, then file the rest.
            const int released = ReleaseUnmatchedItems(app);
            unsigned count = 0;
            for (const auto& item : catalog->items) count += OrganizeItem(app, item, false) ? 1 : 0;
            auto summary = L"已整理 " + std::to_wstring(count) + L" 个桌面项目。";
            if (released) summary += L"\n" + std::to_wstring(released) + L" 个不再符合规则，已回到桌面。";
            MessageBoxW(app.tray, summary.c_str(), L"自动整理", MB_OK | MB_ICONINFORMATION);
        } else if (complete) {
            ApplyNewDesktopFiles(app, *catalog);
        } else {
            app.organizeAllPending = false;
        }
        SetRuleAvailability(app, complete);
        if (app.ruleDirty) {
            ScheduleRuleRead(app, 1200);
        }
    }
}

NOTIFYICONDATAW TrayIcon(const Application& app) {
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.hWnd = app.tray;
    icon.uID = trayIconId;
    return icon;
}

void CreateTrayIcon(Application& app) {
    auto icon = TrayIcon(app);
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage = trayEvent;
    const UINT dpi = GetDpiForSystem();
    const auto custom = static_cast<HICON>(LoadImageW(app.instance, MAKEINTRESOURCEW(IDI_DESKFENCES), IMAGE_ICON,
        GetSystemMetricsForDpi(SM_CXSMICON,dpi), GetSystemMetricsForDpi(SM_CYSMICON,dpi), LR_DEFAULTCOLOR));
    icon.hIcon = custom ? custom : LoadIconW(nullptr, IDI_APPLICATION);
    lstrcpynW(icon.szTip, L"DeskFences · 显示或隐藏围栏", ARRAYSIZE(icon.szTip));
    app.trayReady = Shell_NotifyIconW(NIM_MODIFY, &icon) || Shell_NotifyIconW(NIM_ADD, &icon);
    if (custom) DestroyIcon(custom);
    icon.uVersion = NOTIFYICON_VERSION_4;
    app.modernTray = app.trayReady && Shell_NotifyIconW(NIM_SETVERSION, &icon);
    if (app.trayReady) KillTimer(app.tray,trayRetryTimer);
    else {
        SetTimer(app.tray,trayRetryTimer,2000,nullptr);
        if (app.fencesHidden && !app.peekShortcut.Registered()) ToggleVisibility(app);
    }
}

void ConfigurePageMenu(HMENU menu, const Application& app, HMONITOR monitor, const Fence* owner,
                       UINT firstCommand = firstViewPageId) {
    const auto current = ActivePage(app, monitor);
    for (int index = GetMenuItemCount(menu) - 1; index >= 0; --index) {
        DeleteMenu(menu, static_cast<UINT>(index), MF_BYPOSITION);
    }
    for (std::uint32_t page = 0; page < PageCount(app,monitor); ++page) {
        const auto label = L"显示第 " + std::to_wstring(page + 1) + L" 页";
        const UINT flags = (current == page ? MF_CHECKED : 0) |
                           (page == 0 || CanSwitchPage(app) ? MF_ENABLED : MF_GRAYED);
        AppendMenuW(menu, MF_STRING | flags, firstCommand + page, label.c_str());
    }
    if (owner) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        for (std::uint32_t page = 0; page < PageCount(app,monitor); ++page) {
            const auto label = L"移到第 " + std::to_wstring(page + 1) + L" 页";
            const UINT flags = page == owner->desktopPage || (page != 0 && !CanSwitchPage(app))
                ? MF_GRAYED : MF_ENABLED;
            AppendMenuW(menu, MF_STRING | flags, firstMovePageId + page, label.c_str());
        }
    }
}

void CreateFenceFromTray(Application& app, HMONITOR monitor, bool todo) {
    if (todo && !plugins::TodoPluginAvailable(app.layoutFile)) {
        MessageBoxW(app.tray, L"请先在“设置 → 插件”中安装并启用待办插件。",
                    L"DeskFences", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (app.fences.size() >= layout::maxFences) {
        MessageBoxW(app.tray, L"已达到原型的围栏数量上限。", L"DeskFences", MB_ICONINFORMATION);
        return;
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) {
        layout::FenceState state{};
        state.bounds = {0, 0, 460, 300};
        state.type = todo ? layout::FenceType::Todo : layout::FenceType::Files;
        if (auto* created = CreateFence(app, todo ? &state : nullptr, SW_SHOWNORMAL)) {
            SaveChanges(*created);
        }
        return;
    }
    const auto page = ActivePage(app, monitor);
    const LONG offset = 32 + 24 * static_cast<LONG>(std::count_if(app.fences.begin(), app.fences.end(),
        [monitor, page](const auto& item) {
            return IsSelectedFence(*item) && FenceMonitor(*item) == monitor && item->desktopPage == page;
        }) % 6);
    const LONG left = info.rcWork.left + offset;
    const LONG top = info.rcWork.top + offset;
    layout::FenceState state;
    state.bounds = layout::FitToDisplay({left, top, left + 460, top + 300});
    state.desktopPage = page;
    state.type = todo ? layout::FenceType::Todo : layout::FenceType::Files;
    if (auto* created = CreateFence(app, &state, SW_SHOWNORMAL)) {
        SaveChanges(*created);
    }
}

BOOL CALLBACK AddMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto& monitors = *reinterpret_cast<std::vector<HMONITOR>*>(data);
    monitors.push_back(monitor);
    return TRUE;
}

bool SystemUsesLightTheme() {
    HKEY key = nullptr;
    DWORD value = 0, size = sizeof(value);
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
            KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
    const bool present = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr,
        reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS;
    RegCloseKey(key);
    return present && value != 0;
}

void RequestExit() {
    if (ui::DialogsClosing()) return;
    ui::CloseDialogsForExit();
    PostQuitMessage(0);
}

void ShowAbout(HWND owner) {
    const std::wstring text =
        L"DeskFences\n"
        L"版本 " + std::wstring(appVersion) + L"\n\n"
        L"DeskFences 是一款 Windows 原生桌面整理软件。\n"
        L"它支持文件围栏、折叠展开、多桌面页面、文件夹门户、规则整理、布局快照、插件和 Peek 快捷键。\n\n"
        L"构建方式：Windows 原生 C++20 · x64 · WiX MSI\n"
        L"源码目录：H:\\yycode\\deskfences\n"
        L"Git 地址：https://github.com/perfectddt/deskfences";
    MessageBoxW(owner, text.c_str(), L"关于 DeskFences", MB_OK | MB_ICONINFORMATION);
}

void ShowTrayMenu(Application& app, POINT point) {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    AppendMenuW(menu, MF_STRING, settingsId, L"设置");
    AppendMenuW(menu, MF_STRING | (app.pinned ? MF_CHECKED : MF_UNCHECKED), pinId, L"置顶");
    AppendMenuW(menu, MF_STRING | (app.snap ? MF_CHECKED : MF_UNCHECKED), snapId, L"吸附对齐");
    app.trayTheme.charcoal = true;
    app.trayTheme.light = SystemUsesLightTheme();
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, visibilityId, app.fencesHidden ? L"显示全部围栏" : L"隐藏全部围栏");
    AppendMenuW(menu, MF_STRING, peekId, peek::MenuLabel(app.peekShortcut).c_str());
    AppendMenuW(menu, MF_STRING, peekSettingsId, L"Peek 快捷键…");
    AppendMenuW(menu, MF_STRING | (app.desktopMode ? MF_CHECKED : MF_UNCHECKED),
                desktopModeId, L"桌面模式");
    AppendMenuW(menu, MF_STRING, organizeTrayId, L"自动整理");
    const bool arranged = app.autoArrangeKnown ? app.autoArrange : desktop::IconAutoArrange();
    AppendMenuW(menu, MF_STRING | (arranged ? MF_CHECKED : MF_UNCHECKED), autoArrangeId, L"桌面图标自动排列");
    if (const HMENU specials = CreatePopupMenu()) {
        const auto icons = desktop::SpecialDesktopIcons();
        for (std::size_t index = 0; index < icons.size(); ++index) {
            const UINT flags = desktop::SpecialDesktopIconHidden(icons[index].guid) ? MF_UNCHECKED : MF_CHECKED;
            AppendMenuW(specials, MF_STRING | flags, firstSpecialIconId + static_cast<UINT>(index),
                (std::wstring(L"显示") + icons[index].name).c_str());
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(specials), L"桌面特殊图标");
    }
    if (const HMENU shells = CreatePopupMenu()) {
        UINT added = 0;
        const auto folders = desktop::ShellFolders();
        for (std::size_t index = 0; index < folders.size() && added < 40; ++index) {
            const bool present = std::any_of(app.fences.begin(), app.fences.end(), [&](const auto& fence) {
                if (std::any_of(fence->shelvedItems.begin(), fence->shelvedItems.end(),
                        [&](const std::wstring& path) { return desktop::SamePath(path, folders[index].path); }))
                    return true;
                const auto count = fence->list ? SendMessageW(fence->list, LB_GETCOUNT, 0, 0) : 0;
                for (LRESULT row = 0; row < count; ++row) {
                    const auto path = ReadItem(fence->list, row);
                    if (path && desktop::SamePath(*path, folders[index].path)) return true;
                }
                return false;
            });
            if (!present) continue;
            const UINT flags = desktop::ShellFolderShown(app.layoutFile, folders[index].path) ? MF_CHECKED : MF_UNCHECKED;
            AppendMenuW(shells, MF_STRING | flags, firstShellFolderId + static_cast<UINT>(index),
                (std::wstring(L"显示") + folders[index].name).c_str());
            ++added;
        }
        if (added) AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(shells), L"系统文件夹");
        else DestroyMenu(shells);
    }
    const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
    std::vector<HMONITOR> monitors;
    EnumDisplayMonitors(nullptr, nullptr, AddMonitor, reinterpret_cast<LPARAM>(&monitors));
    if (const HMENU pageMenu = CreatePopupMenu()) {
        if (monitors.size() > 1) {
            for (std::size_t index = 0; index < monitors.size(); ++index) {
                HMENU screen = CreatePopupMenu();
                if (!screen) {
                    continue;
                }
                const UINT command = trayDisplayBase + static_cast<UINT>(index) * trayDisplayStride;
                const auto display = monitors[index];
                ConfigurePageMenu(screen, app, display, nullptr, command);
                AppendMenuW(screen, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(screen, MF_STRING, command + layout::pageCount, L"在此屏当前页新建围栏");
                auto name = DisplayKey(display);
                if (!name.empty()) {
                    name = name.substr(name.find_last_of(L'\\') + 1);
                } else {
                    name = L"显示器 " + std::to_wstring(index + 1);
                }
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                if (GetMonitorInfoW(display, &info) && (info.dwFlags & MONITORINFOF_PRIMARY)) {
                    name += L"（主屏）";
                }
                AppendMenuW(pageMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(screen), name.c_str());
            }
        } else {
            ConfigurePageMenu(pageMenu, app, monitor, nullptr);
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(pageMenu), L"页面");
    }
    AppendMenuW(menu, MF_STRING, createId, L"在当前页新建围栏");
    if (plugins::TodoPluginAvailable(app.layoutFile))
        AppendMenuW(menu, MF_STRING, todoCreateId, L"在当前页新建待办围栏");
    AppendMenuW(menu, MF_STRING, snapshotsId, L"布局快照");
    AppendMenuW(menu, MF_STRING, pluginsId, L"插件管理");
    AppendMenuW(menu, MF_STRING, aboutId, L"关于 DeskFences…");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, exitId, L"退出 DeskFences");
    app.trayTheme.Refresh(app.tray, menu);
    // Capture the shell popup before activating our owner. Explorer can keep the
    // hidden-icons panel above another topmost window, so put the menu beside it.
    const HWND previousForeground = GetForegroundWindow();
    MONITORINFO work{};
    work.cbSize = sizeof(work);
    TPMPARAMS avoid{};
    avoid.cbSize = sizeof(avoid);
    UINT flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_VERTICAL | TPM_RIGHTALIGN;
    if (GetMonitorInfoW(monitor, &work)) {
        const HWND traySurface = GetAncestor(WindowFromPoint(point), GA_ROOT);
        wchar_t name[64]{};
        GetClassNameW(traySurface, name, 64);
        const bool overflow = lstrcmpW(name, L"TopLevelWindowForOverflowXamlIsland") == 0 ||
            lstrcmpW(name, L"NotifyIconOverflowWindow") == 0 || lstrcmpW(name, L"OverflowIslandWindow") == 0;
        if (overflow) GetWindowRect(traySurface, &avoid.rcExclude);
        else if (work.rcWork.bottom < work.rcMonitor.bottom)
            avoid.rcExclude = {work.rcMonitor.left, work.rcWork.bottom, work.rcMonitor.right, work.rcMonitor.bottom};
        else if (work.rcWork.top > work.rcMonitor.top)
            avoid.rcExclude = {work.rcMonitor.left, work.rcMonitor.top, work.rcMonitor.right, work.rcWork.top};
        else if (work.rcWork.left > work.rcMonitor.left)
            avoid.rcExclude = {work.rcMonitor.left, work.rcMonitor.top, work.rcWork.left, work.rcMonitor.bottom};
        else if (work.rcWork.right < work.rcMonitor.right)
            avoid.rcExclude = {work.rcWork.right, work.rcMonitor.top, work.rcMonitor.right, work.rcMonitor.bottom};

        const auto& panel = avoid.rcExclude;
        const int gap = MulDiv(4, GetDpiForWindow(app.tray), 96);
        if (!IsRectEmpty(&panel)) {
            if (panel.top - work.rcWork.top >= work.rcWork.bottom - panel.bottom) {
                point.y = panel.top - gap;
                flags |= TPM_BOTTOMALIGN;
            } else {
                point.y = panel.bottom + gap;
            }
        }
        point.x = std::clamp(point.x, work.rcWork.left, work.rcWork.right - 1);
        point.y = std::clamp(point.y, work.rcWork.top, work.rcWork.bottom - 1);
    }
    SetForegroundWindow(app.tray);
    const UINT command = TrackPopupMenuEx(menu, flags, point.x, point.y, app.tray,
        IsRectEmpty(&avoid.rcExclude) ? nullptr : &avoid);
    DestroyMenu(menu);
    PostMessageW(app.tray, WM_NULL, 0, 0);
    if (command == visibilityId) {
        ToggleVisibility(app);
    } else if (command == settingsId && !app.fences.empty()) {
        OpenSettings(*app.fences.front());
    } else if (command == pinId) {
        app.pinned = !app.pinned;
        SyncDesktop(app, true);
    } else if (command == snapId) {
        app.snap = !app.snap;
        app.pageOptions.fencesHidden = app.fencesHidden;
        app.pageOptions.desktopMode = app.desktopMode;
        app.pageOptions.pinned = app.pinned;
        app.pageOptions.snap = app.snap;
        pages::Save(app.layoutFile, app.pageOptions);
    } else if (command == peekId) {
        const bool entering = !app.peeking;
        TogglePeek(app);
        if (entering && previousForeground != app.tray) {
            app.previousForeground = previousForeground;
        }
    } else if (command == desktopModeId) {
        ToggleDesktopMode(app, app.fences.empty() ? nullptr : app.fences.front()->window);
    } else if (command == organizeTrayId) {
        app.organizeAllPending = true;
        if (!app.ruleRead) {
            app.ruleRead = desktop::StartCatalog();
            if (app.ruleRead) SetTimer(app.tray, ruleReadTimer, 125, nullptr);
            else app.organizeAllPending = false;
        }
    } else if (command == autoArrangeId) {
        app.autoArrange = !(app.autoArrangeKnown ? app.autoArrange : desktop::IconAutoArrange());
        app.autoArrangeKnown = true;
        desktop::SetIconAutoArrange(app.autoArrange);
        desktop::SaveIconAutoArrange(app.layoutFile, app.autoArrange);
    } else if (command >= firstSpecialIconId &&
               command < firstSpecialIconId + desktop::SpecialDesktopIcons().size()) {
        const auto& icon = desktop::SpecialDesktopIcons()[command - firstSpecialIconId];
        desktop::SetSpecialDesktopIconHidden(icon.guid, !desktop::SpecialDesktopIconHidden(icon.guid));
    } else if (command >= firstShellFolderId && command < firstShellFolderId + 40) {
        const auto folders = desktop::ShellFolders();
        const auto index = static_cast<std::size_t>(command - firstShellFolderId);
        if (index < folders.size()) {
            const bool shown = desktop::ShellFolderShown(app.layoutFile, folders[index].path);
            desktop::SetShellFolderShown(app.layoutFile, folders[index].path, !shown);
            RefreshShellFolders(app);
            SaveLayout(app);
        }
    } else if (command == createId) {
        CreateFenceFromTray(app, monitor);
    } else if (command == todoCreateId) {
        CreateFenceFromTray(app, monitor, true);
    } else if (command == snapshotsId) {
        OpenSnapshots(app, app.tray);
    } else if (command == pluginsId) {
        OpenPlugins(app, app.tray);
    } else if (command == aboutId) {
        ShowAbout(app.tray);
    } else if (command == peekSettingsId) {
        OpenPeekSettings(app, app.tray);
    } else if (command >= firstViewPageId && command < firstViewPageId + layout::pageCount) {
        SelectDesktopPage(app, monitor, command - firstViewPageId);
    } else if (command >= trayDisplayBase) {
        const auto index = (command - trayDisplayBase) / trayDisplayStride;
        const auto page = (command - trayDisplayBase) % trayDisplayStride;
        if (index < monitors.size()) {
            if (page == layout::pageCount) {
                CreateFenceFromTray(app, monitors[index]);
            } else {
                SelectDesktopPage(app, monitors[index], page);
            }
        }
    } else if (command == exitId) {
        RequestExit();
    } else {
        auto icon = TrayIcon(app);
        Shell_NotifyIconW(NIM_SETFOCUS, &icon);
    }
}

LRESULT CALLBACK TrayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* creation = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
    }
    auto* app = reinterpret_cast<Application*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (app && message == iconReady) {
        app->iconCache.Pump();
        for (const auto& fence : app->fences) {
            if (IsWindowVisible(fence->list) && !IsIconic(fence->window)) {
                InvalidateRect(fence->list, nullptr, FALSE);
            }
        }
        return 0;
    }
    if (app && app->taskbarCreated && message == app->taskbarCreated) {
        CreateTrayIcon(*app);
        SyncDesktop(*app, true);
        UpdateRuleMonitoring(*app, true);
        SetTimer(window, topologyTimer, 200, nullptr);
        if (!app->pageIconsParked.empty() || app->pageOptions.iconAlign)
            SetTimer(window, iconParkTimer, 750, nullptr);
        if (app->desktopMode) SetTimer(window, iconFenceTimer, iconFencePoll, nullptr);
        return 0;
    }
    if (app && message == desktopFilesChanged) {
        LONG event = 0;
        if (desktop::AcknowledgeChange(wParam, lParam, &event)) {
            if (app->organizerEnabled && WatchActive(*app) &&
                (event == SHCNE_CREATE || event == SHCNE_RENAMEITEM || event == SHCNE_UPDATEDIR)) {
                app->ruleDirty = true;
                if (!app->ruleRead) {
                    ScheduleRuleRead(*app, 1200);
                }
            }
        }
        return 0;
    }
    if (app && message == WM_TIMER && (wParam == ruleDebounceTimer || wParam == ruleReadTimer)) {
        HandleRuleTimer(*app, wParam);
        return 0;
    }
    if (app && message == desktopSync) {
        SyncDesktop(*app);
        for (const auto& fence : app->fences) UpdateFade(*fence);
        return 0;
    }
    if (app && (message == todoEditId || message == todoFocusId || message == todoReloadId)) {
        if (message == todoReloadId) {
            RefreshOpenTodoFences(*app);
            return 0;
        }
        if (message == todoFocusId) {
            const auto editor = reinterpret_cast<HWND>(lParam);
            if (IsWindow(editor)) {
                SetFocus(editor);
                SendMessageW(editor, EM_SETSEL, 0, -1);
            }
            return 0;
        }
        const auto target = reinterpret_cast<HWND>(lParam);
        for (const auto& fence : app->fences) {
            if (fence->window != target) continue;
            if (fence->todoPluginView) {
                if (message == todoReloadId && fence->todoPlugin && fence->todoPlugin->reload)
                    fence->todoPlugin->reload(fence->todoPluginView);
                else if (message == todoEditId && fence->todoPlugin)
                    SendMessageW(fence->todoPluginView, todoEditId, 0, 0);
            }
        }
        return 0;
    }
    if (app && message == arrangeDesktopIcons) {
        ArrangeDesktopIconsNow(*app);
        return 0;
    }
    if (app && message == iconDragNotice) {
        OnIconDrag(*app, static_cast<int>(wParam));
        return 0;
    }
    if (app && message == switchDesktopPage) {
        const auto monitor = reinterpret_cast<HMONITOR>(lParam);
        const auto count = PageCount(*app,monitor);
        const auto step = wParam ? 1 : count - 1;
        SelectDesktopPage(*app,monitor,(ActivePage(*app,monitor) + step) % count);
        return 0;
    }
    if (app && message == WM_HOTKEY && (wParam == previousPageHotkey || wParam == nextPageHotkey)) {
        const auto monitor = CursorMonitor();
        const auto count = PageCount(*app,monitor);
        const auto step = wParam == nextPageHotkey ? 1 : count - 1;
        SelectDesktopPage(*app,monitor,(ActivePage(*app,monitor) + step) % count);
        return 0;
    }
    if (app && message == backdropReady) {
        RepaintBackdrops(*app, false);
        return 0;
    }
    if (app && message == WM_SETTINGCHANGE && wParam == SPI_SETDESKWALLPAPER) {
        RepaintBackdrops(*app, true);
        return 0;
    }
    if (app && (message == WM_DISPLAYCHANGE || message == reconcilePages)) {
        SetTimer(window, topologyTimer, 200, nullptr);
        return 0;
    }
    if (app && message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA) {
        SetTimer(window, topologyTimer, 200, nullptr);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == trayRetryTimer) {
        CreateTrayIcon(*app);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == desktopIconsTimer) {
        SyncDesktopIcons(*app, false);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == iconDragSettleTimer) {
        if (!app->pageIconSettle.empty()) iconpages::MoveTo(app->pageIconSettle);
        if (--app->pageIconSettleLeft > 0) return 0;
        KillTimer(window, iconDragSettleTimer);
        app->pageIconSettle.clear();
        ReleaseIconPositions(*app);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == iconParkTimer) {
        if (!app->pageIconsParked.empty()) CheckParkedIcons(*app);
        else if (app->pageOptions.iconAlign && !app->pageIconDrag &&
            GetTickCount64() - app->pageIconArrangedAt >= 600) QuantizeDesktopIcons(*app);
        return 0;
    }
    // Not while a drag is going on: the icon in hand is where the user is putting it, and it
    // is looked at when the button comes up.
    if (app && message == WM_TIMER && wParam == iconFenceTimer) {
        if (!app->pageIconDrag && !app->pageIconDropPending) ClearIconsFromFences(*app);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == iconPlaceTimer) {
        KillTimer(window, iconPlaceTimer);
        for (const auto& fence : app->fences) {
            if (UsesDesktopIcons(*fence)) PlaceFenceIcons(*fence);
            else RefreshFenceFolder(*fence);
        }
        return 0;
    }
    if (app && message == WM_TIMER && wParam == showDesktopTimer) {
        if (GetTickCount64() > app->showDesktopUntil || !app->desktopMode) {
            KillTimer(window, showDesktopTimer);
            SyncDesktop(*app);
            return 0;
        }
        const bool needs = std::any_of(app->fences.begin(), app->fences.end(), [](const auto& fence) {
            return KeepFenceVisible(*fence) && FenceNeedsReveal(*fence);
        });
        if (needs) SyncDesktop(*app);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == snapshotDailyTimer) {
        SaveDailySnapshot(*app);
        return 0;
    }
    if (app && message == WM_TIMER && wParam == snapshotChangeTimer) {
        KillTimer(window, snapshotChangeTimer);
        if (app->snapshotOnChange && !app->savingSnapshot) {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            wchar_t name[48]{};
            swprintf_s(name, L"变动 %04u-%02u-%02u %02u-%02u-%02u",
                now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
            if (const auto state = CaptureLayout(*app)) {
                app->savingSnapshot = true;
                snapshots::SaveAutomatic(app->layoutFile, *state, name);
                app->savingSnapshot = false;
            }
        }
        return 0;
    }
    if (app && message == WM_TIMER && wParam == topologyTimer) {
        KillTimer(window, topologyTimer);
        ReconcileTopology(*app);
        return 0;
    }
    if (app && message == WM_ENTERIDLE && wParam == MSGF_MENU) {
        app->trayTheme.RoundVisible(window);
        return 0;
    }
    if (app && message == WM_INITMENUPOPUP) {
        app->trayTheme.Refresh(window, reinterpret_cast<HMENU>(wParam));
        return 0;
    }
    if (app && message == WM_MEASUREITEM) {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (item && app->trayTheme.Measure(*item)) return TRUE;
    }
    if (app && message == WM_DRAWITEM) {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item && app->trayTheme.Draw(*item)) return TRUE;
    }
    if (app && message == trayEvent) {
        const UINT event = app->modernTray ? LOWORD(lParam) : static_cast<UINT>(lParam);
        if (event == WM_CONTEXTMENU || event == WM_RBUTTONUP) {
            POINT point{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
            if (!app->modernTray) {
                GetCursorPos(&point);
            }
            ShowTrayMenu(*app, point);
        } else if (event == NIN_SELECT || event == NIN_KEYSELECT || event == WM_LBUTTONUP) {
            ToggleVisibility(*app);
        }
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void ShowFenceMenu(Fence& fence, POINT point) {
    const HWND owner = fence.window;
    if (point.x == -1 && point.y == -1) {
        RECT anchor{};
        GetWindowRect(fence.more, &anchor);
        point = {anchor.left, anchor.bottom + 3};
    }
    fence.ownMenu = true;
    fence.menuTheme.light = SystemUsesLightTheme();
    const UINT command = TrackPopupMenu(fence.actions, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN,
                                        point.x, point.y, 0, owner, nullptr);
    fence.ownMenu = false;
    if (command && IsWindow(owner)) PostMessageW(owner, WM_COMMAND, command, 0);
}

INT_PTR CALLBACK RenameFenceProc(HWND dialog,UINT message,WPARAM wParam,LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& fence = *reinterpret_cast<Fence*>(parameter);
        SetWindowLongPtrW(dialog,DWLP_USER,parameter);
        SendDlgItemMessageW(dialog,841,EM_SETLIMITTEXT,layout::maxFenceNameLength,0);
        SetDlgItemTextW(dialog,841,TabLabel(fence).c_str());
        SendDlgItemMessageW(dialog,841,EM_SETSEL,0,-1);
        SetFocus(GetDlgItem(dialog,841));
        return FALSE;
    }
    auto* fence = reinterpret_cast<Fence*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!fence || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    if (LOWORD(wParam) == IDOK) {
        wchar_t name[layout::maxFenceNameLength+1]{};
        GetDlgItemTextW(dialog,841,name,static_cast<int>(std::size(name)));
        const auto previous = fence->appearance;
        auto style = previous;
        style.name = name;
        if (ApplyFenceAppearance(*fence,style) && SaveChanges(*fence)) EndDialog(dialog,IDOK);
        else {
            ApplyFenceAppearance(*fence,previous);
            SetDlgItemTextW(dialog,842,L"保存失败，请检查数据目录。控制字符不能用于名称。");
        }
        return TRUE;
    }
    return FALSE;
}

void ChooseFiles(Fence& fence,bool reference) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) return;
    FILEOPENDIALOGOPTIONS options{};
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dialog->SetTitle(reference ? L"选择要添加引用的文件" : L"选择要移动到围栏的文件");
    files::Paths paths;
    fence.app.desktopPickerOpen = true;
    if (SUCCEEDED(dialog->Show(fence.window))) {
        IShellItemArray* items = nullptr;
        if (SUCCEEDED(dialog->GetResults(&items))) {
            DWORD count = 0;
            items->GetCount(&count);
            for (DWORD index=0; index<count; ++index) {
                IShellItem* item = nullptr;
                PWSTR name = nullptr;
                if (SUCCEEDED(items->GetItemAt(index,&item))) {
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))) { paths.emplace_back(name); CoTaskMemFree(name); }
                    item->Release();
                }
            }
            items->Release();
        }
    }
    dialog->Release();
    fence.app.desktopPickerOpen = false;
    if (!paths.empty()) ImportFiles(fence,paths,reference);
}

LRESULT CALLBACK FenceProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* creation = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        static_cast<Fence*>(creation->lpCreateParams)->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
    }
    auto* fence = reinterpret_cast<Fence*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!fence) {
        return DefWindowProcW(window, message, wParam, lParam);
    }

    switch (message) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        return DefWindowProcW(window, message, wParam, -1);
    case WM_GETMINMAXINFO: {
        auto* sizes = reinterpret_cast<MINMAXINFO*>(lParam);
        sizes->ptMinTrackSize.x = ScaleForFence(*fence, 195);
        sizes->ptMinTrackSize.y = Collapsed(*fence) ? HeaderHeight(*fence) : ScaleForFence(*fence, 112);
        return 0;
    }
    case WM_CREATE: {
        const auto button = [window](int id, const wchar_t* label) {
            return CreateWindowExW(0, L"BUTTON", label,
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        };
        fence->addButton = button(addId, L"添加文件或围栏");
        fence->more = button(moreId, L"更多操作");
        fence->list = CreateItemView(*fence);
        if (!fence->list || !fence->more || !fence->addButton) {
            return -1;
        }
        SendMessageW(fence->list, WM_SETFONT,
                     reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        UpdateFenceFonts(*fence);
        UpdateRowHeight(*fence);
        if (!fence->appearance.hideItems && !TodoFence(*fence)) ShowWindow(fence->list, SW_SHOWNA);
        HMENU actions = fence->actions = CreatePopupMenu();
        if (!actions) return -1;
        fence->addMenu = CreatePopupMenu();
        AppendMenuW(fence->addMenu,MF_STRING,createId,L"新建围栏");
        if (plugins::TodoPluginAvailable(fence->app.layoutFile))
            AppendMenuW(fence->addMenu,MF_STRING,todoCreateId,L"新建待办围栏");
        AppendMenuW(fence->addMenu,MF_STRING,portalId,L"新建文件夹门户");
        if (fence->portalRoot.empty()) {
            AppendMenuW(fence->addMenu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(fence->addMenu,MF_STRING,addFilesId,L"添加文件（移动）…");
            AppendMenuW(fence->addMenu,MF_STRING,addReferencesId,L"添加文件引用…");
            AppendMenuW(fence->addMenu,MF_STRING,desktopImportId,L"从桌面添加…");
        }
        AppendMenuW(actions,MF_STRING,renameFenceId,L"重命名");
        if (const auto style = CreatePopupMenu()) {
            AppendMenuW(style,MF_STRING,appearanceId,L"围栏外观…");
            AppendMenuW(style,MF_STRING,templatesId,L"样式模板…");
            AppendMenuW(actions,MF_POPUP,reinterpret_cast<UINT_PTR>(style),L"围栏样式");
        }
        AppendMenuW(actions, MF_STRING, rollupId, L"折叠围栏");
        AppendMenuW(actions,MF_STRING,lockFenceId,L"锁定位置与大小");
        AppendMenuW(actions,MF_STRING,snapId,L"吸附对齐");
        if (const auto screens = fence->displayMenu = CreatePopupMenu())
            AppendMenuW(actions, MF_POPUP, reinterpret_cast<UINT_PTR>(screens), L"移到显示器");
        if (const auto view = fence->viewMenu = CreatePopupMenu()) {
            int command = firstViewId;
            for (const auto* label : {L"列表（图标在左）", L"小图标", L"中等图标", L"大图标", L"超大图标", L"网格（当前图标大小）"})
                AppendMenuW(view, MF_STRING, command++, label);
            AppendMenuW(view, MF_STRING, detailsViewId, L"详细信息");
            AppendMenuW(view, MF_STRING, tilesViewId, L"平铺");
            AppendMenuW(view, MF_STRING, contentViewId, L"内容");
            AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(view, MF_STRING, detailsPaneId, L"详细信息窗格");
            AppendMenuW(view, MF_STRING, previewPaneId, L"预览窗格");
            AppendMenuW(view, MF_STRING, extensionsId, L"显示文件扩展名");
            if (const auto show = fence->showMenu = CreatePopupMenu()) {
                AppendMenuW(show, MF_STRING, showItemsId, L"显示围栏项目");
                AppendMenuW(show, MF_STRING, extensionsId, L"文件扩展名");
                AppendMenuW(show, MF_STRING, compactId, L"紧凑视图");
                AppendMenuW(view, MF_POPUP, reinterpret_cast<UINT_PTR>(show), L"显示");
            }
            AppendMenuW(actions, MF_POPUP, reinterpret_cast<UINT_PTR>(view), L"查看");
        }
        if (const HMENU sort = fence->sortMenu = CreatePopupMenu()) {
            int id = firstSortId;
            for (const auto* label : {L"无", L"名称", L"大小", L"项目类型", L"创建日期", L"修改日期", L"加入顺序", L"打开次数"}) {
                AppendMenuW(sort, MF_STRING, id++, label);
            }
            AppendMenuW(sort, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(sort, MF_STRING, reverseSortId, L"倒序");
            AppendMenuW(actions, MF_POPUP, reinterpret_cast<UINT_PTR>(sort), L"排序方式");
        }
        fence->pageMenu = CreatePopupMenu();
        if (fence->pageMenu) {
            ConfigurePageMenu(fence->pageMenu, fence->app, nullptr, fence);
            AppendMenuW(actions, MF_POPUP, reinterpret_cast<UINT_PTR>(fence->pageMenu), L"页面");
        }
        fence->movePageMenu = CreatePopupMenu();
        if (fence->movePageMenu) AppendMenuW(actions,MF_POPUP,reinterpret_cast<UINT_PTR>(fence->movePageMenu),L"移到桌面页");
        fence->mirrorPageMenu = CreatePopupMenu();
        if (fence->mirrorPageMenu) AppendMenuW(actions,MF_POPUP,reinterpret_cast<UINT_PTR>(fence->mirrorPageMenu),L"复制到桌面页");
        HMENU tabsMenu = CreatePopupMenu();
        if (tabsMenu) {
            fence->tabActions = tabsMenu;
            fence->tabDestinations = CreatePopupMenu();
            if (fence->tabDestinations) {
                AppendMenuW(fence->tabDestinations, MF_STRING | MF_GRAYED, 0, L"没有其他围栏");
                AppendMenuW(tabsMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(fence->tabDestinations),
                            L"合并到其他围栏");
            }
            AppendMenuW(tabsMenu, MF_STRING | MF_GRAYED, detachTabId, L"拆出当前标签");
            AppendMenuW(tabsMenu, MF_STRING | MF_GRAYED, moveTabLeftId, L"左移当前标签");
            AppendMenuW(tabsMenu, MF_STRING | MF_GRAYED, moveTabRightId, L"右移当前标签");
            AppendMenuW(actions, MF_POPUP, reinterpret_cast<UINT_PTR>(tabsMenu), L"标签");
        }
        if (TodoFence(*fence)) {
            AppendMenuW(actions, MF_STRING, closeFenceId, L"关闭围栏");
        } else if (fence->portalRoot.empty()) {
            AppendMenuW(actions, MF_STRING, removeId, L"移出围栏");
            AppendMenuW(actions, MF_STRING, openFilesId, L"打开围栏文件夹");
            AppendMenuW(actions, MF_STRING, closeFenceId, L"关闭围栏");
            const auto receive = [fence](const files::Paths& paths, files::DropMode mode) {
                return fence->app.fileDragSource != fence->window && ImportFiles(*fence, paths, mode);
            };
            const auto notice = [fence](bool active, files::DropMode mode) {
                const std::wstring hint = !active ? L"" : mode == files::DropMode::Reference ? L"添加引用 · 保留原路径" :
                    mode == files::DropMode::Folder ? L"移入围栏文件夹" : L"显示在围栏 · 桌面不再显示图标";
                if (fence->dragHint != hint) {
                    fence->dragHint = hint;
                    InvalidateRect(fence->window,nullptr,FALSE);
                }
            };
            if (auto* target = files::DropTarget(window,receive,notice)) {
                fence->fileDropRegistered = SUCCEEDED(RegisterDragDrop(fence->list,target));
                fence->headerDropRegistered = SUCCEEDED(RegisterDragDrop(window,target));
                target->Release();
            }
        } else {
            auto destination = std::make_shared<std::filesystem::path>();
            if (auto* target = portal::CreateDropTarget(window, destination)) {
                if (SUCCEEDED(RegisterDragDrop(fence->list, target))) {
                    fence->dropFolder = std::move(destination);
                }
                target->Release();
            }
            AppendMenuW(actions, MF_STRING | MF_GRAYED, upId, L"返回上级");
            AppendMenuW(actions, MF_STRING | MF_GRAYED, backId, L"后退");
            AppendMenuW(actions, MF_STRING | MF_GRAYED, forwardId, L"前进");
            AppendMenuW(actions, MF_STRING, refreshId, L"刷新");
        }
        AppendMenuW(actions, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(actions, MF_STRING, aboutId, L"关于 DeskFences…");
        AppendMenuW(actions, MF_STRING, settingsId, L"设置…");
        ResizeFenceChildren(*fence);
        return 0;
    }
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED && KeepFenceVisible(*fence)) {
            if (!fence->holdingDesktop) {
                desktop::AttachToDesktop(window);
                ShowFenceAtDesktopDepth(*fence);
            }
            return 0;
        }
        if (fence->quietResize) {
            ResizeFenceChildren(*fence, false);
            return 0;
        }
        if (fence->list) {
            ResizeFenceChildren(*fence);
        }
        if (fence->appearance.fadeWhenIdle) PostMessageW(window, fadeRecheck, 0, 0);
        return 0;
    case WM_MOVE:
        // The move loop copies the existing pixels. Erasing on every step flashes.
        if (fence->useWallpaper && !fence->sizingFrame) {
            UpdateBackdrop(*fence);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
        }
        return 0;
    case backdropReady:
        RepaintBackdrops(fence->app, false);
        return 0;
    case fadeRecheck:
        UpdateFade(*fence);
        return 0;
    case WM_SHOWWINDOW:
        if (!wParam) {
            ResetPointer(*fence);
            CancelFadeTracking(*fence);
        }
        if (fence->appearance.fadeWhenIdle) {
            if (wParam) {
                PostMessageW(window, fadeRecheck, 0, 0);
            } else {
                StopFade(*fence);
                CancelFadeTracking(*fence);
            }
        }
        break;
    case pointerRecheck: {
        if (!IsWindowEnabled(window)) {
            CancelFadeTracking(*fence);
            ResetPointer(*fence);
            return 0;
        }
        POINT point{};
        const HWND hit = GetCursorPos(&point) ? WindowFromPoint(point) : nullptr;
        if (hit && GetAncestor(hit, GA_ROOT) == window) {
            POINT local = point;
            ScreenToClient(window, &local);
            UpdateHeaderButtonHover(*fence, HeaderButtonAt(*fence, local));
            const bool nonClient = hit == window &&
                FenceHitTest(*fence, MAKELPARAM(point.x, point.y)) != HTCLIENT;
            ArmFadeTracking(*fence, hit, nonClient);
            if (fence->rolledUp && !fence->hoverExpanded && fence->appearance.expandOnHover &&
                !fence->showingRollupHint && !fence->sizingFrame) {
                FadeMouseMove(*fence, hit, nonClient);
            }
        } else if (!fence->menuOpen && !fence->sizingFrame && !fence->showingRollupHint) {
            // Changing the rollup region makes Windows report a leave even while the
            // pointer is still over the fence. Collapsing there makes the folded title
            // and the expanded window replace each other on every frame.
            if (PointerInsideRollup(*fence, point)) SetTimer(window, rollupPointerTimer, 32, nullptr);
            else ResetPointer(*fence);
        }
        UpdateFade(*fence);
        return 0;
    }
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
        if (fence->desktopSizeHit && GetCapture() == window) DragDesktopMove(*fence, window);
        FadeMouseMove(*fence, window, message == WM_NCMOUSEMOVE);
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE && fence->desktopSizeHit) {
            FinishDesktopMove(*fence, window, true);
            return 0;
        }
        // On the desktop the list never has the focus (see selection), so these keys arrive
        // here. The list's selection is what they act on.
        if (!Collapsed(*fence) && !fence->appearance.hideItems && !TodoFence(*fence) &&
            SendMessageW(fence->list, LB_GETSELCOUNT, 0, 0) > 0) {
            if (wParam == VK_DELETE) {
                DeleteFenceItems(*fence);
                return 0;
            }
            if (wParam == VK_F2) {
                RenameFenceItem(*fence);
                return 0;
            }
        }
        break;
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
        FadeMouseLeave(*fence, window, message == WM_NCMOUSELEAVE);
        break;
    case WM_LBUTTONDOWN: {
        const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        // The desktop host eats the activating press, so the second click of a double-click
        // arrives as another down. Treat that as the double-click the list never receives.
        if (UsesDesktopIcons(*fence) && !HeaderButtonAt(*fence, point)) {
            UINT mouse = WM_LBUTTONDOWN;
            if (PromoteDesktopDoubleClick(window, mouse)) {
                SendMessageW(window, WM_LBUTTONDBLCLK, wParam, lParam);
                return 0;
            }
        }
        if (const HWND button = HeaderButtonAt(*fence, point)) {
            fence->pressedHeaderButton = button;
            SetCapture(window);
            InvalidateHeader(*fence);
            return 0;
        }
        break;
    }
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONUP:
        // A desktop fence hides its list and shows the shell's icons. The click lands on this
        // window, so the list never sees it. Open or menu the icon under the pointer.
        if (UsesDesktopIcons(*fence) && !Collapsed(*fence) && !fence->appearance.hideItems) {
            POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClientToScreen(window, &screen);
            if (message == WM_LBUTTONDBLCLK) {
                const RECT header = HeaderRect(*fence);
                const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                if (point.y >= header.top && point.y < header.bottom) break;
            }
            if (const auto path = IconUnder(*fence, screen)) {
                if (message == WM_LBUTTONDBLCLK) {
                    if (!desktop::OpenReference(window, path->native()))
                        MessageBoxW(window, L"无法打开此项目，请检查原路径。", L"DeskFences", MB_ICONWARNING);
                    return 0;
                }
                fence->menuPaths = {path->native()};
                fence->menuPoint = screen;
                fence->menuExtended = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                fence->menuRefresh = false;
                PostMessageW(window, showItemMenu, 0, 0);
                return 0;
            }
        }
        break;
    case WM_LBUTTONUP: {
        if (fence->desktopSizeHit) {
            FinishDesktopMove(*fence, window, false);
            return 0;
        }
        const HWND pressed = std::exchange(fence->pressedHeaderButton, nullptr);
        if (pressed) {
            if (GetCapture() == window) ReleaseCapture();
            InvalidateHeader(*fence);
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (HeaderButtonAt(*fence, point) == pressed) {
                const int command = pressed == fence->more ? moreId : addId;
                PostMessageW(window, WM_COMMAND, MAKEWPARAM(command, BN_CLICKED),
                             reinterpret_cast<LPARAM>(pressed));
            }
            return 0;
        }
        break;
    }
    case WM_CAPTURECHANGED:
        if (fence->desktopSizeHit && reinterpret_cast<HWND>(lParam) != window)
            FinishDesktopMove(*fence, window, true);
        if (fence->pressedHeaderButton) {
            fence->pressedHeaderButton = nullptr;
            InvalidateHeader(*fence);
        }
        break;
    case WM_ENTERMENULOOP:
    case WM_EXITMENULOOP:
        fence->menuOpen = message == WM_ENTERMENULOOP;
        if (fence->menuOpen) AnimateHeaderShade(*fence, true);
        else if (!fence->hovered) AnimateHeaderShade(*fence, false);
        if (!fence->menuOpen) PostMessageW(window, pointerRecheck, 0, 0);
        UpdateFade(*fence);
        break;
    case WM_ENTERIDLE:
        if (wParam == MSGF_MENU && fence->ownMenu) fence->menuTheme.RoundVisible(window);
        break;
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (item && fence->menuTheme.Measure(*item)) return TRUE;
        if (item && item->CtlID == listId) {
            item->itemHeight = RowHeight(*fence);
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item && fence->menuTheme.Draw(*item)) return TRUE;
        if (item && item->CtlID == listId && item->hwndItem == fence->list) {
            if (!TodoFence(*fence) && !GridView(*fence)) {
                DrawFenceItem(*fence, *item);
                // The place a moved item will take: in front of the row the pointer is over. The
                // rows are drawn one by one, so the line is drawn with that row.
                if (fence->reorderOver >= 0) {
                    const bool end = fence->reorderOver >= static_cast<int>(SendMessageW(fence->list, LB_GETCOUNT, 0, 0));
                    const UINT lineAt = end ? fence->reorderOver - 1 : fence->reorderOver;
                    if (item->itemID == lineAt && item->itemID != static_cast<UINT>(fence->reorderFrom)) {
                        const LONG x = end ? item->rcItem.right - 3 : item->rcItem.left;
                        RECT line{x, item->rcItem.top + 2, x + 3, item->rcItem.bottom - 2};
                        PaintFill(item->hDC, line, GetSysColor(COLOR_HIGHLIGHT));
                    }
                    if (item->itemID == static_cast<UINT>(fence->reorderFrom)) {
                        // Shade the item that is being moved.
                        PaintFill(item->hDC, item->rcItem, BlendColor(fence->bodyColor, fence->backgroundText, 28));
                    }
                }
            }
            return TRUE;
        }
        if (item && (item->hwndItem == fence->more || item->hwndItem == fence->addButton)) {
            return TRUE;
        }
        if (item && item->hwndItem == fence->tabs && item->itemID != static_cast<UINT>(-1)) {
            DrawFenceTab(*fence, *item);
            return TRUE;
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        BufferedPaint(dc, paint.rcPaint, [&](HDC memory) {
        PaintSurface(*fence, memory, window, paint.rcPaint, fence->bodyColor);
        const RECT header = HeaderRect(*fence);
        RECT overlap{};
        if (IntersectRect(&overlap, &paint.rcPaint, &header)) DrawHeader(*fence, memory);
        if (TodoFence(*fence) && !fence->todoPluginView && !Collapsed(*fence) && !fence->appearance.hideItems) {
            RECT area{};
            GetClientRect(window, &area);
            const int inset = ScaleForFence(*fence, 12);
            const bool headerBottom = HeaderAnchoredBottom(*fence);
            RECT body{area.left + inset,
                      headerBottom ? area.top + inset : header.bottom + inset,
                      area.right - inset,
                      headerBottom ? header.top - inset : area.bottom - inset};
            if (body.bottom > body.top && body.right > body.left) {
                const int saved = SaveDC(memory);
                if (fence->bodyFont) SelectObject(memory, fence->bodyFont);
                SetBkMode(memory, TRANSPARENT);
                SetTextColor(memory, BlendColor(fence->bodyColor, fence->backgroundText, 60));
                DrawTextW(memory, L"未安装待办插件\r\n请在 设置 → 插件 → 待办设置 中安装 DeskFences.Todo.dll",
                          -1, &body, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
                RestoreDC(memory, saved);
            }
        }
        DrawSidePane(*fence, memory);
        if (!IsRectEmpty(&fence->detailsHeader)) {
            const auto& header = fence->detailsHeader;
            const int width = header.right - header.left;
            const int inset = ScaleForFence(*fence, 8);
            const LONG positions[]{header.left, header.left + width * 53 / 100, header.left + width * 78 / 100, header.right};
            constexpr const wchar_t* labels[]{L"名称", L"类型", L"大小"};
            const int saved = SaveDC(memory);
            PaintFill(memory, header, BlendColor(fence->bodyColor, fence->backgroundText, 10));
            if (fence->bodyFont) SelectObject(memory, fence->bodyFont);
            SetBkMode(memory, TRANSPARENT);
            SetTextColor(memory, fence->backgroundText);
            for (int index = 0; index < 3; ++index) {
                RECT cell{positions[index] + inset, header.top, positions[index + 1], header.bottom};
                DrawTextW(memory, labels[index], -1, &cell, DT_SINGLELINE | DT_VCENTER);
            }
            RestoreDC(memory, saved);
        }
        });
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CONTEXTMENU:
        if (reinterpret_cast<HWND>(wParam) == fence->list) {
            POINT point{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
            const bool keyboard=point.x == -1 && point.y == -1;
            LRESULT row=SendMessageW(fence->list,LB_GETCURSEL,0,0);
            if (!keyboard) {
                POINT local=point;
                ScreenToClient(fence->list,&local);
                if (GridView(fence->appearance)) {
                    const auto grid=MeasureGrid(*fence);
                    int column=0;
                    while(column+1<grid.columns && local.x>=grid.Edge(column+1)) ++column;
                    row=local.x>=grid.Edge(grid.columns) ? LB_ERR :
                        (fence->firstGridRow+local.y/grid.height)*grid.columns+column;
                    if(row>=grid.items) row=LB_ERR;
                } else {
                    const auto hit=SendMessageW(fence->list,LB_ITEMFROMPOINT,0,MAKELPARAM(local.x,local.y));
                    row=HIWORD(hit) ? LB_ERR : LOWORD(hit);
                }
            } else GetCursorPos(&point);
            if(row>=0) {
                std::wstring path;
                if(fence->portalRoot.empty()) path=ReadItem(fence->list,row).value_or(L"");
                else if(const auto* entry=PortalEntry(*fence,row)) path=(fence->listing.folder/entry->name).native();
                if(!path.empty()) {
                    if (SendMessageW(fence->list,LB_GETSEL,row,0) <= 0)
                        SendMessageW(fence->list,LB_SETCURSEL,row,0);
                    InvalidateRect(fence->list,nullptr,FALSE);
                    UpdateSidePane(*fence);
                    const auto previous=path;
                    std::vector<std::wstring> paths;
                    for (const auto index : selection::Indices(fence->list)) {
                        if (fence->portalRoot.empty()) {
                            if (const auto item = ReadItem(fence->list,index)) paths.push_back(*item);
                        } else if (const auto* entry = PortalEntry(*fence,index)) paths.push_back((fence->listing.folder/entry->name).native());
                    }
                    if (paths.empty()) paths.push_back(path);
                    fence->menuPaths = std::move(paths);
                    fence->menuPoint = point;
                    fence->menuExtended = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    fence->menuRefresh = true;
                    PostMessageW(window, showItemMenu, 0, 0);
                    return 0;
                }
            }
        }
        ShowFenceMenu(*fence, {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        return 0;
    case showItemMenu: {
        auto paths = std::move(fence->menuPaths);
        fence->menuPaths.clear();
        if (paths.empty()) return 0;
        const auto point = fence->menuPoint;
        const bool extended = fence->menuExtended;
        const bool refresh = fence->menuRefresh;
        const auto previous = paths.front();
        const bool single = paths.size() == 1;
        if (!shellmenu::Show(window, paths, point, extended))
            MessageBoxW(window, L"无法读取这些项目的系统菜单。", L"DeskFences", MB_ICONWARNING);
        // Showing the menu activates this desktop child, which lifts the icon view.
        if (fence->app.tray) PostMessageW(fence->app.tray, desktopSync, 0, 0);
        if (!refresh) return 0;
        const auto path = paths.empty() ? std::wstring{} : paths.front();
        if (single && path != previous) {
            for (const auto& item : fence->app.fences) {
                if (!item->portalRoot.empty()) continue;
                const auto index = SendMessageW(item->list, LB_FINDSTRINGEXACT, -1,
                    reinterpret_cast<LPARAM>(previous.c_str()));
                if (index == LB_ERR) continue;
                SendMessageW(item->list, LB_DELETESTRING, index, 0);
                SendMessageW(item->list, LB_INSERTSTRING, index, reinterpret_cast<LPARAM>(path.c_str()));
                if (item->desktopItems.erase(previous)) item->desktopItems.insert(path);
                item->itemInfo.erase(previous);
                if (item->appearance.sortBy != layout::SortBy::None) SortFence(*item);
                InvalidateRect(item->list, nullptr, FALSE);
            }
            SaveChanges(*fence);
            SyncDesktopIcons(fence->app);
        }
        fence->itemInfo.clear();
        if (fence->portalRoot.empty()) RefreshManagedFiles(*fence);
        if (!fence->portalRoot.empty()) LoadPortal(*fence, fence->listing.folder, Navigation::Refresh);
        return 0;
    }
    case iconReady:
        fence->app.iconCache.Pump();
        if (IsWindowVisible(fence->list)) InvalidateRect(fence->list, nullptr, FALSE);
        return 0;
    case WM_CTLCOLORLISTBOX:
        if (fence->backgroundBrush && reinterpret_cast<HWND>(lParam) == fence->list) {
            const auto context = reinterpret_cast<HDC>(wParam);
            SetBkColor(context, fence->bodyColor);
            SetTextColor(context, fence->backgroundText);
            if (!fence->frosted.pixels.empty()) return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
            return reinterpret_cast<LRESULT>(fence->backgroundBrush);
        }
        break;
    case WM_CTLCOLORBTN:
        return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
    case WM_ERASEBKGND:
        return 1;
    case WM_NOTIFY: {
        const auto* notice = reinterpret_cast<const NMHDR*>(lParam);
        if (notice && fence->tabs && notice->hwndFrom == fence->tabs &&
            notice->code == static_cast<UINT>(TCN_SELCHANGE)) {
            const int selected = TabCtrl_GetCurSel(fence->tabs);
            if (selected >= 0) {
                PostMessageW(window, selectFenceTab, static_cast<WPARAM>(selected), 0);
            }
            return 0;
        }
        break;
    }
    case selectFenceTab:
        SelectTab(*fence, static_cast<std::size_t>(wParam));
        return 0;
    case WM_INITMENUPOPUP:
        if (reinterpret_cast<HMENU>(wParam) == fence->actions) {
            CheckMenuItem(fence->actions,lockFenceId,MF_BYCOMMAND | (fence->appearance.locked ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(fence->actions,rollupId,MF_BYCOMMAND | (fence->rolledUp ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(fence->actions,snapId,MF_BYCOMMAND | (fence->app.snap ? MF_CHECKED : MF_UNCHECKED));
        }
        if (fence->displayMenu && reinterpret_cast<HMENU>(wParam) == fence->displayMenu) {
            while (GetMenuItemCount(fence->displayMenu) > 0) DeleteMenu(fence->displayMenu, 0, MF_BYPOSITION);
            fence->displayTargets.clear();
            const auto topology = desktop::ReadTopology();
            for (std::size_t index = 0; index < topology.displays.size(); ++index) {
                const auto& display = topology.displays[index];
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                if (!GetMonitorInfoW(display.handle, &info)) continue;
                const auto label = L"显示器 " + std::to_wstring(index + 1) + L" · " +
                    std::to_wstring(info.rcMonitor.right - info.rcMonitor.left) + L" × " +
                    std::to_wstring(info.rcMonitor.bottom - info.rcMonitor.top) + (display.primary ? L"（主屏）" : L"");
                const bool current = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) == display.handle;
                AppendMenuW(fence->displayMenu, MF_STRING | (current ? MF_CHECKED : MF_UNCHECKED),
                    firstMoveDisplayId + fence->displayTargets.size(), label.c_str());
                fence->displayTargets.push_back(display.handle);
            }
        }
        if (fence->viewMenu && reinterpret_cast<HMENU>(wParam) == fence->viewMenu) {
            const auto& style = fence->appearance;
            const auto selected = std::find(gridSizes.begin(), gridSizes.end(), style.iconSize);
            const auto command = style.iconGrid ? firstViewId + static_cast<int>(selected - gridSizes.begin()) :
                style.itemView == layout::ItemView::List ? firstViewId : detailsViewId + static_cast<int>(style.itemView) - 1;
            CheckMenuRadioItem(fence->viewMenu, firstViewId, contentViewId, command, MF_BYCOMMAND);
            CheckMenuItem(fence->viewMenu, detailsPaneId, MF_BYCOMMAND | (style.detailsPane ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(fence->viewMenu, previewPaneId, MF_BYCOMMAND | (style.previewPane ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(fence->viewMenu, extensionsId, MF_BYCOMMAND | (style.hideExtensions ? MF_UNCHECKED : MF_CHECKED));
        }
        if (fence->showMenu && reinterpret_cast<HMENU>(wParam) == fence->showMenu) {
            const auto& style = fence->appearance;
            CheckMenuItem(fence->showMenu, showItemsId, MF_BYCOMMAND | (style.hideItems ? MF_UNCHECKED : MF_CHECKED));
            CheckMenuItem(fence->showMenu, extensionsId, MF_BYCOMMAND | (style.hideExtensions ? MF_UNCHECKED : MF_CHECKED));
            CheckMenuItem(fence->showMenu, compactId, MF_BYCOMMAND | (style.compactItems ? MF_CHECKED : MF_UNCHECKED));
        }
        if (fence->sortMenu && reinterpret_cast<HMENU>(wParam) == fence->sortMenu) {
            CheckMenuRadioItem(fence->sortMenu, firstSortId, reverseSortId - 1,
                firstSortId + static_cast<UINT>(fence->appearance.sortBy), MF_BYCOMMAND);
            EnableMenuItem(fence->sortMenu, reverseSortId, MF_BYCOMMAND |
                (fence->appearance.sortBy == layout::SortBy::None ? MF_GRAYED : MF_ENABLED));
            CheckMenuItem(fence->sortMenu, reverseSortId, MF_BYCOMMAND |
                (fence->appearance.sortDescending ? MF_CHECKED : MF_UNCHECKED));
        }
        if (fence->tabDestinations && reinterpret_cast<HMENU>(wParam) == fence->tabDestinations) {
            UpdateTabDestinations(*fence);
        }
        if (fence->pageMenu && reinterpret_cast<HMENU>(wParam) == fence->pageMenu) {
            ConfigurePageMenu(fence->pageMenu, fence->app, FenceMonitor(*fence), fence);
        }
        if (fence->movePageMenu && reinterpret_cast<HMENU>(wParam) == fence->movePageMenu) {
            while (GetMenuItemCount(fence->movePageMenu) > 0) DeleteMenu(fence->movePageMenu,0,MF_BYPOSITION);
            for (unsigned page = 0; page < PageCount(fence->app,FenceMonitor(*fence)); ++page) {
                const auto label = L"第 " + std::to_wstring(page + 1) + L" 页";
                const auto flags = page == fence->desktopPage ? MF_CHECKED : MF_ENABLED;
                AppendMenuW(fence->movePageMenu,MF_STRING | flags,firstMovePageId + page,label.c_str());
            }
        }
        if (fence->mirrorPageMenu && reinterpret_cast<HMENU>(wParam) == fence->mirrorPageMenu) {
            while (GetMenuItemCount(fence->mirrorPageMenu) > 0) DeleteMenu(fence->mirrorPageMenu,0,MF_BYPOSITION);
            for (unsigned page = 0; page < PageCount(fence->app,FenceMonitor(*fence)); ++page) {
                const auto label = L"第 " + std::to_wstring(page + 1) + L" 页";
                const bool present = page == fence->desktopPage ||
                    std::find(fence->mirroredPages.begin(), fence->mirroredPages.end(), page) != fence->mirroredPages.end();
                AppendMenuW(fence->mirrorPageMenu, MF_STRING | (present ? MF_CHECKED : MF_ENABLED),
                            firstMirrorPageId + page, label.c_str());
            }
        }
        if (menus::Contains(fence->actions,reinterpret_cast<HMENU>(wParam)) ||
            menus::Contains(fence->addMenu,reinterpret_cast<HMENU>(wParam)))
            fence->menuTheme.Refresh(window,reinterpret_cast<HMENU>(wParam));
        break;
    case WM_ACTIVATE:
        if (fence->app.tray && fence->app.desktopMode && !fence->app.peeking) {
            PostMessageW(fence->app.tray, desktopSync, 0, 0);
        }
        if (fence->appearance.fadeWhenIdle) PostMessageW(window, fadeRecheck, 0, 0);
        break;
    case WM_SETFOCUS:
        // Focus can still arrive from a child control. Put the fences back above the icons.
        if (desktop::HostedOnDesktop(window) && fence->app.tray)
            PostMessageW(fence->app.tray, desktopSync, 0, 0);
        break;
    case WM_MOUSEACTIVATE: {
        // Activating any desktop child raises Explorer's icon view over every fence,
        // and the system then cancels the caption drag before the window moves.
        // Eat the click and do the move or the click ourselves.
        if (!desktop::HostedOnDesktop(window)) break;
        POINT cursor{};
        if (GetCursorPos(&cursor)) {
            POINT local = cursor;
            ScreenToClient(window, &local);
            const HWND child = ChildWindowFromPointEx(window, local,
                CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
            // A click on the plugin, its buttons, or the list belongs to that child.
            // Eating it here made those buttons look gone: the window stayed painted
            // and never received the click.
            if (child && child != window) return MA_NOACTIVATE;
        }
        UINT mouse = 0;
        WPARAM hit = HTCLIENT;
        DecodeMouseActivate(wParam, lParam, mouse, hit);
        PromoteDesktopDoubleClick(window, mouse);
        if (hit == HTNOWHERE) hit = FenceHitTest(*fence, GetMessagePos());
        const bool left = mouse == WM_LBUTTONDOWN || mouse == WM_LBUTTONDBLCLK ||
            mouse == WM_NCLBUTTONDOWN || mouse == WM_NCLBUTTONDBLCLK;
        const bool right = mouse == WM_RBUTTONDOWN || mouse == WM_RBUTTONDBLCLK ||
            mouse == WM_NCRBUTTONDOWN;
        if (left && mouse != WM_LBUTTONDBLCLK && mouse != WM_NCLBUTTONDBLCLK &&
            hit != HTCLIENT && hit != static_cast<WPARAM>(HTERROR) && !fence->appearance.locked) {
            if (hit == HTCAPTION && (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) return MA_NOACTIVATEANDEAT;
            StartDesktopMove(*fence, window, hit);
        } else if (left && (mouse == WM_LBUTTONDBLCLK || mouse == WM_NCLBUTTONDBLCLK) && hit == HTCAPTION) {
            ToggleRollup(*fence, true);
        } else if (right && hit == HTCAPTION && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
            return MA_NOACTIVATEANDEAT;
        } else if (mouse) {
            PostClientClick(window, mouse);
        }
        return MA_NOACTIVATEANDEAT;
    }
    case WM_ENTERSIZEMOVE: {
        fence->sizingFrame = true;
        UpdateFade(*fence);
        GetWindowRect(window, &fence->moveOrigin);
        POINT cursor{};
        if (GetCursorPos(&cursor)) fence->moveGrab = {cursor.x - fence->moveOrigin.left, cursor.y - fence->moveOrigin.top};
        fence->moveSnappedX = fence->moveSnappedY = false;
        fence->movingTitle = false;
        PreviewMerge(*fence, nullptr);
        return 0;
    }
    case WM_MOVING: {
        fence->movingTitle = true;
        if (auto* bounds = reinterpret_cast<RECT*>(lParam)) {
            if (fence->app.settingsOpen && fence->app.tray) {
                MSG queued{};
                while (PeekMessageW(&queued, fence->app.tray, desktopSync, desktopSync, PM_REMOVE)) {}
            }
            POINT cursor{};
            if (GetCursorPos(&cursor)) {
                const LONG width = bounds->right - bounds->left;
                const LONG height = bounds->bottom - bounds->top;
                bounds->left = cursor.x - fence->moveGrab.x;
                bounds->top = cursor.y - fence->moveGrab.y;
                bounds->right = bounds->left + width;
                bounds->bottom = bounds->top + height;
            }
            if (fence->app.snap && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
                const int threshold = std::max(8, MulDiv(12, GetDpiForWindow(window), 96));
                const int releaseX = fence->moveSnappedX ? threshold + 8 : threshold;
                const int releaseY = fence->moveSnappedY ? threshold + 8 : threshold;
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                if (GetMonitorInfoW(MonitorFromRect(bounds, MONITOR_DEFAULTTONEAREST), &info)) {
                    LONG bestX = 0, bestY = 0;
                    int bestAbsX = releaseX + 1, bestAbsY = releaseY + 1;
                    const auto consider = [&](LONG delta, LONG& best, int& bestAbs, int release) {
                        const int magnitude = std::abs(static_cast<int>(delta));
                        if (magnitude <= release && magnitude < bestAbs) { bestAbs = magnitude; best = delta; }
                    };
                    const auto considerRect = [&](const RECT& target) {
                        consider(target.left - bounds->left, bestX, bestAbsX, releaseX);
                        consider(target.right - bounds->right, bestX, bestAbsX, releaseX);
                        consider(target.right - bounds->left, bestX, bestAbsX, releaseX);
                        consider(target.left - bounds->right, bestX, bestAbsX, releaseX);
                        consider(target.top - bounds->top, bestY, bestAbsY, releaseY);
                        consider(target.bottom - bounds->bottom, bestY, bestAbsY, releaseY);
                        consider(target.bottom - bounds->top, bestY, bestAbsY, releaseY);
                        consider(target.top - bounds->bottom, bestY, bestAbsY, releaseY);
                    };
                    considerRect(info.rcWork);
                    for (const auto& other : fence->app.fences) {
                        RECT otherBounds{};
                        if (other.get() != fence && IsWindowVisible(other->window) && GetWindowRect(other->window, &otherBounds))
                            considerRect(otherBounds);
                    }
                    fence->moveSnappedX = bestAbsX <= releaseX;
                    fence->moveSnappedY = bestAbsY <= releaseY;
                    if (fence->moveSnappedX) { bounds->left += bestX; bounds->right += bestX; }
                    if (fence->moveSnappedY) { bounds->top += bestY; bounds->bottom += bestY; }
                } else {
                    fence->moveSnappedX = fence->moveSnappedY = false;
                }
            } else {
                fence->moveSnappedX = fence->moveSnappedY = false;
            }
        }
        PreviewMerge(*fence, MergeTargetAtCursor(*fence));
        return TRUE;
    }
    case WM_EXITSIZEMOVE: {
        fence->sizingFrame = false;
        UpdateFade(*fence);
        const bool movedByTitle = std::exchange(fence->movingTitle, false);
        PreviewMerge(*fence, nullptr);
        if (!IsZoomed(window) && !IsIconic(window)) {
            RECT bounds{};
            if (GetWindowRect(window, &bounds)) {
                // A page gesture can cancel a caption drag after the window has already
                // shifted a few pixels. Put it back unless this was a real title drag.
                if (movedByTitle && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) &&
                    (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
                    PositionFence(*fence, fence->preferredBounds);
                    return 0;
                }
                if (movedByTitle && !EqualRect(&bounds, &fence->moveOrigin) &&
                    !(GetAsyncKeyState(VK_ESCAPE) & 0x8000)) {
                    if (auto* target = MergeTargetAtCursor(*fence)) {
                        GroupWith(*fence, *target);
                        return 0;
                    }
                }
                if (fence->rolledUp) {
                    bounds.right = bounds.left + (fence->preferredBounds.right - fence->preferredBounds.left);
                    bounds.bottom = bounds.top + (fence->preferredBounds.bottom - fence->preferredBounds.top);
                }
                const HMONITOR previous = FenceMonitor(*fence);
                fence->preferredBounds = bounds;
                const HMONITOR current = FenceMonitor(*fence);
                if (current != previous) {
                    fence->desktopPage = ActivePage(fence->app, current);
                    std::erase(fence->mirroredPages, fence->desktopPage);
                }
                SharePlacement(*fence);
                SaveChanges(*fence);
            }
        }
        if (fence->useWallpaper) {
            UpdateBackdrop(*fence);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
        }
        if (desktop::HostedOnDesktop(window) && movedByTitle) {
            RECT vacated = fence->moveOrigin;
            RECT current{};
            if (GetWindowRect(window, &current)) UnionRect(&vacated, &vacated, &current);
            RepaintDesktopArea(GetParent(window), vacated);
        }
        return 0;
    }
    case WM_NCLBUTTONDOWN:
        // Holding both buttons is the page gesture, not a fence drag.
        if (wParam == HTCAPTION && (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) return 0;
        break;
    case WM_NCRBUTTONDOWN:
        if (wParam == HTCAPTION && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return 0;
        break;
    case WM_NCLBUTTONDBLCLK:
        if (wParam == HTCAPTION) {
            ToggleRollup(*fence, true);
            return 0;
        }
        break;
    case WM_WINDOWPOSCHANGING: {
        auto* pos = reinterpret_cast<WINDOWPOS*>(lParam);
        // An intentional close must be allowed to hide. Blocking it leaves the window up.
        if (fence->closing) break;
        if (pos && KeepFenceVisible(*fence) && !fence->holdingDesktop && !desktop::HideAllowed(window) &&
            (IsWindowVisible(window) || IsIconic(window))) {
            const bool iconic = pos->x <= -32000 || pos->y <= -32000;
            const bool bury = !(pos->flags & SWP_NOZORDER) && desktop::SinksBelowDesktop(pos->hwndInsertAfter);
            const bool sink = (pos->flags & SWP_HIDEWINDOW) || iconic || bury;
            if (sink) {
                pos->flags &= ~SWP_HIDEWINDOW;
                pos->flags |= SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW;
                WatchShowDesktop(fence->app);
            }
        }
        break;
    }
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_MINIMIZE && KeepFenceVisible(*fence)) {
            desktop::AttachToDesktop(window);
            ShowFenceAtDesktopDepth(*fence);
            WatchShowDesktop(fence->app);
            return 0;
        }
        if ((wParam & 0xFFF0) == SC_MAXIMIZE && fence->rolledUp) {
            ToggleRollup(*fence);
        }
        break;
    case WM_SYSKEYDOWN:
        if (wParam == VK_F4 && (lParam & (1L << 29))) {
            PostMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    case WM_NCHITTEST:
        return FenceHitTest(*fence, lParam);
    case WM_DISPLAYCHANGE:
        if (fence->app.tray) {
            PostMessageW(fence->app.tray, reconcilePages, 0, 0);
        } else if (!IsZoomed(window) && !IsIconic(window)) {
            PositionFence(*fence, fence->preferredBounds);
        }
        return 0;
    case WM_DPICHANGED: {
        auto bounds = *reinterpret_cast<const RECT*>(lParam);
        if (fence->rolledUp) {
            bounds.bottom = bounds.top + (fence->preferredBounds.bottom - fence->preferredBounds.top);
        }
        PositionFence(*fence, bounds);
        UpdateFenceFonts(*fence);
        UpdateRowHeight(*fence);
        ResizeFenceChildren(*fence);
        return 0;
    }
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wParam);
        const bool added = fence->portalRoot.empty() && AddDroppedPaths(*fence, drop);
        DragFinish(drop);
        if (added) {
            if (fence->appearance.sortBy != layout::SortBy::None) SortFence(*fence);
            SaveChanges(*fence);
        }
        return 0;
    }
    case WM_TIMER:
        if (wParam == managedFilesTimer) {
            if (fence->app.movingFiles || selection::Active(fence->list)) return 0;
            KillTimer(window,managedFilesTimer);
            RefreshManagedFiles(*fence);
            return 0;
        }
        if (wParam == fadeDelayTimer || wParam == fadeFrameTimer) {
            HandleFadeTimer(*fence, wParam);
            return 0;
        }
        if (wParam == rollupFrameTimer) {
            AdvanceRollup(*fence);
            return 0;
        }
        if (wParam == rollupPointerTimer) {
            POINT point{};
            if (!GetCursorPos(&point) || !PointerInsideRollup(*fence, point)) {
                KillTimer(window, rollupPointerTimer);
                if (!fence->menuOpen && !fence->sizingFrame && !fence->showingRollupHint) ResetPointer(*fence);
                return 0;
            }
            const HWND hit = WindowFromPoint(point);
            if (hit && GetAncestor(hit, GA_ROOT) == window) {
                KillTimer(window, rollupPointerTimer);
                PostMessageW(window, pointerRecheck, 0, 0);
            }
            return 0;
        }
        if (wParam == headerShadeTimer) {
            AdvanceHeaderShade(*fence);
            return 0;
        }
        if (wParam == portalTimer) {
            if (selection::Active(fence->list)) return 0;
            FinishPortal(*fence);
            return 0;
        }
        if (wParam == changeTimer) {
            if (selection::Active(fence->list)) return 0;
            KillTimer(window, changeTimer);
            if (!fence->job && fence->directoryDirty) {
                fence->directoryDirty = false;
                LoadPortal(*fence, fence->listing.folder, Navigation::Refresh);
            }
            return 0;
        }
        break;
    case folderChanged:
        if (fence->watcher && wParam == fence->watcher->token) {
            fence->directoryDirty = true;
            if (!fence->job) {
                SetTimer(window, changeTimer, 200, nullptr);
            }
        }
        return 0;
    case managedFilesChanged:
        if (fence->managedWatch && fence->managedWatch->token == wParam) SetTimer(window,managedFilesTimer,150,nullptr);
        return 0;
    case WM_CLOSE:
        RequestExit();
        return 0;
    case WM_DESTROY:
        fence_shell::CloseFolder(fence->folderBrowser);
        fence_shell::DestroyBackdrop(fence->iconBackdrop);
        if (fence->fileDropRegistered) RevokeDragDrop(fence->list);
        if (fence->headerDropRegistered) RevokeDragDrop(window);
        if (fence->dropFolder) {
            fence->dropFolder->clear();
            RevokeDragDrop(fence->list);
        }
        break;
    case WM_NCDESTROY:
        StopFade(*fence);
        StopHeaderShade(*fence);
        CancelFadeTracking(*fence);
        fence->watcher.reset();
        fence->managedWatch.reset();
        if (fence->backgroundBrush) {
            DeleteObject(fence->backgroundBrush);
            fence->backgroundBrush = nullptr;
        }
        if (fence->todoPluginView && fence->todoPlugin && fence->todoPlugin->destroy)
            fence->todoPlugin->destroy(std::exchange(fence->todoPluginView, nullptr));
        if (fence->todoPluginModule) FreeLibrary(std::exchange(fence->todoPluginModule, nullptr));
        if (fence->actions) DestroyMenu(fence->actions);
        if (fence->addMenu) DestroyMenu(fence->addMenu);
        if (fence->headingFont) DeleteObject(fence->headingFont);
        if (fence->bodyFont) DeleteObject(fence->bodyFont);
        if (fence->referenceFont) DeleteObject(fence->referenceFont);
        if (fence->managedFont) DeleteObject(fence->managedFont);
        if (fence->desktopFont) DeleteObject(fence->desktopFont);
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    case WM_COMMAND: {
        const auto command = LOWORD(wParam);
        if (command == addId) {
            RECT anchor = HeaderButtonRect(*fence, true);
            MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
            fence->ownMenu = true;
            fence->menuTheme.light = SystemUsesLightTheme();
            const auto chosen = TrackPopupMenu(fence->addMenu,TPM_RETURNCMD | TPM_RIGHTALIGN,
                anchor.right,anchor.bottom+3,0,window,nullptr);
            fence->ownMenu = false;
            if (chosen) PostMessageW(window,WM_COMMAND,chosen,0);
            return 0;
        }
        if (command == addFilesId || command == addReferencesId) { ChooseFiles(*fence,command == addReferencesId); return 0; }
        if (command == renameFenceId) {
            fence->app.appearanceOpen=true;
            ui::ShowDialog(fence->app.instance,MAKEINTRESOURCEW(840),window,RenameFenceProc,reinterpret_cast<LPARAM>(fence));
            fence->app.appearanceOpen=false;
            return 0;
        }
        if (command == templatesId) {
            fence->app.appearanceOpen=true;
            presets::Open(fence->app.instance,window,fence->app.layoutFile,fence->appearance,[fence](layout::Appearance style) {
                const auto previous = fence->appearance;
                if (!ApplyFenceAppearance(*fence,style)) return false;
                if (SaveChanges(*fence)) return true;
                ApplyFenceAppearance(*fence,previous);
                return false;
            });
            fence->app.appearanceOpen=false;
            return 0;
        }
        if (command == lockFenceId) {
            auto style = fence->appearance;
            style.locked = !style.locked;
            const auto previous = fence->appearance;
            if (ApplyFenceAppearance(*fence,style) && !SaveChanges(*fence)) ApplyFenceAppearance(*fence,previous);
            return 0;
        }
        if (command == snapId) {
            fence->app.snap = !fence->app.snap;
            fence->app.pageOptions.fencesHidden = fence->app.fencesHidden;
            fence->app.pageOptions.desktopMode = fence->app.desktopMode;
            fence->app.pageOptions.pinned = fence->app.pinned;
            fence->app.pageOptions.snap = fence->app.snap;
            pages::Save(fence->app.layoutFile,fence->app.pageOptions);
            return 0;
        }
        if (command >= firstMoveDisplayId && command < firstMoveDisplayId + fence->displayTargets.size()) {
            MoveFenceToDisplay(*fence, fence->displayTargets[command - firstMoveDisplayId]);
            return 0;
        }
        if (command == settingsId) {
            OpenSettings(*fence);
            return 0;
        }
        if (command == aboutId) {
            ShowAbout(window);
            return 0;
        }
        if (command == openFilesId) {
            if (EnsureFolder(*fence)) {
                std::error_code error;
                std::filesystem::create_directories(fence->managedFolder,error);
                if (!error) {
                    WatchManagedFiles(*fence);
                    ShellExecuteW(window,L"open",fence->managedFolder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
                } else MessageBoxW(window,L"无法打开围栏文件夹，请检查数据目录。",L"围栏文件夹",MB_ICONWARNING);
            }
            return 0;
        }
        if (command == listId && HIWORD(wParam) == LBN_SELCHANGE) {
            UpdateSidePane(*fence);
            return 0;
        }
        if (command == moreId) {
            ShowFenceMenu(*fence, {-1, -1});
            return 0;
        }
        if (command == exitId) {
            RequestExit();
            return 0;
        }
        if (command == peekId) {
            TogglePeek(fence->app);
            return 0;
        }
        if (command == peekSettingsId) {
            OpenPeekSettings(fence->app, window);
            return 0;
        }
        if (command == visibilityId) {
            ToggleVisibility(fence->app);
            return 0;
        }
        if (command == snapshotsId) {
            OpenSnapshots(fence->app, window);
            return 0;
        }
        if (command == pluginsId) {
            OpenPlugins(fence->app, window);
            return 0;
        }
        if (command == appearanceId) {
            OpenAppearance(*fence);
            return 0;
        }
        if (command == desktopModeId) {
            ToggleDesktopMode(fence->app, window);
            return 0;
        }
        if (command >= firstViewPageId && command < firstViewPageId + layout::pageCount) {
            SelectDesktopPage(fence->app, FenceMonitor(*fence), command - firstViewPageId);
            return 0;
        }
        if (command >= firstMovePageId && command < firstMovePageId + layout::pageCount) {
            const auto page = static_cast<std::uint32_t>(command - firstMovePageId);
            if (page < PageCount(fence->app,FenceMonitor(*fence)) && page != fence->desktopPage &&
                (page == 0 || CanSwitchPage(fence->app))) {
                fence->desktopPage = page;
                std::erase(fence->mirroredPages, page);
                SharePlacement(*fence);
                SelectDesktopPage(fence->app, FenceMonitor(*fence), page);
                SaveChanges(*fence);
            }
            return 0;
        }
        if (command >= firstMirrorPageId && command < firstMirrorPageId + layout::pageCount) {
            const auto page = static_cast<std::uint32_t>(command - firstMirrorPageId);
            if (page >= PageCount(fence->app, FenceMonitor(*fence)) || page == fence->desktopPage ||
                (page != 0 && !CanSwitchPage(fence->app))) return 0;
            const auto existing = std::find(fence->mirroredPages.begin(), fence->mirroredPages.end(), page);
            if (existing == fence->mirroredPages.end()) fence->mirroredPages.insert(
                std::lower_bound(fence->mirroredPages.begin(), fence->mirroredPages.end(), page), page);
            else fence->mirroredPages.erase(existing);
            SharePlacement(*fence);
            RefreshVisibleFences(fence->app);
            InvalidateHeader(*fence);
            SaveChanges(*fence);
            return 0;
        }
        if (command == rollupId) {
            ToggleRollup(*fence);
            return 0;
        }
        if ((command >= firstViewId && command <= contentViewId) ||
            (command >= detailsPaneId && command <= compactId)) {
            auto style = fence->appearance;
            const auto index = static_cast<std::size_t>(command - firstViewId);
            if (command == showItemsId) style.hideItems = !style.hideItems;
            else if (command == detailsPaneId) style.detailsPane = !style.detailsPane;
            else if (command == previewPaneId) style.previewPane = !style.previewPane;
            else if (command == extensionsId) style.hideExtensions = !style.hideExtensions;
            else if (command == compactId) style.compactItems = !style.compactItems;
            else {
                style.iconGrid = command > firstViewId && command < showItemsId;
                style.itemView = command >= detailsViewId ? static_cast<layout::ItemView>(command - detailsViewId + 1)
                    : layout::ItemView::List;
                if (index > 0 && index < gridSizes.size()) style.iconSize = gridSizes[index];
            }
            if (!ChangeItemView(*fence, style))
                MessageBoxW(window, L"无法切换查看方式。", L"DeskFences", MB_OK | MB_ICONWARNING);
            return 0;
        }
        if (command >= firstSortId && command <= reverseSortId) {
            auto& style = fence->appearance;
            const auto previous = style.sortBy;
            const bool descending = style.sortDescending;
            if (command == reverseSortId) style.sortDescending = !descending;
            else style.sortBy = static_cast<layout::SortBy>(command - firstSortId);
            if (SaveChanges(*fence)) SortFence(*fence);
            else {
                style.sortBy = previous;
                style.sortDescending = descending;
            }
            return 0;
        }
        if (command >= firstTabDestinationId && command < firstTabDestinationId + layout::maxFences) {
            const auto index = static_cast<std::size_t>(command - firstTabDestinationId);
            if (index < fence->app.fences.size() && CanGroupWith(*fence, *fence->app.fences[index])) {
                GroupWith(*fence, *fence->app.fences[index]);
            }
            return 0;
        }
        if (command == detachTabId) {
            DetachTab(*fence);
            return 0;
        }
        if (command == moveTabLeftId || command == moveTabRightId) {
            MoveTab(*fence, command == moveTabLeftId ? -1 : 1);
            return 0;
        }
        if (command == createId || command == todoCreateId || command == portalId) {
            if (fence->app.fences.size() >= layout::maxFences) {
                MessageBoxW(window, L"已达到原型的围栏数量上限。", L"DeskFences", MB_ICONINFORMATION);
            } else {
                layout::FenceState newState;
                newState.bounds = layout::FitToDisplay(fence->preferredBounds);
                newState.desktopPage = fence->desktopPage;
                newState.type = command == todoCreateId ? layout::FenceType::Todo : layout::FenceType::Files;
                if (command == todoCreateId) {
                    OffsetRect(&newState.bounds, 32, 32);
                    newState.bounds = layout::FitToDisplay(newState.bounds);
                }
                if (command == portalId) {
                    const auto folder = portal::ChooseFolder(window);
                    if (folder.empty()) {
                        return 0;
                    }
                    newState.folder = folder.native();
                    OffsetRect(&newState.bounds, 32, 32);
                    newState.bounds = layout::FitToDisplay(newState.bounds);
                    newState.desktopPage = ActivePage(fence->app,
                        MonitorFromRect(&newState.bounds, MONITOR_DEFAULTTONEAREST));
                }
                const auto* state = command == createId ? nullptr : &newState;
                if (auto* created = CreateFence(fence->app, state, SW_SHOWNORMAL, fence)) {
                    SaveChanges(*created);
                } else {
                    MessageBoxW(window, L"新建围栏失败。", L"DeskFences", MB_ICONWARNING);
                }
            }
            return 0;
        }
        if (command == deleteId || command == closeFenceId) {
            DeleteFence(*fence);
            return 0;
        }
        if (command == desktopImportId && fence->portalRoot.empty() && !fence->app.desktopPickerOpen) {
            fence->app.desktopPickerOpen = true;
            std::vector<std::wstring> labels;
            std::vector<HWND> destinations;
            std::size_t selected = 0;
            for (const auto& item : fence->app.fences) {
                if (!item->portalRoot.empty()) continue;
                if (item.get() == fence) selected = destinations.size();
                labels.push_back(TabLabel(*item));
                destinations.push_back(item->window);
            }
            auto choice = desktop::ChooseReferences(fence->app.instance, window, {},
                fence->app.layoutFile, labels, selected, files::DropMode::Desktop);
            fence->app.desktopPickerOpen = false;
            Fence* target = nullptr;
            if (choice.destination < destinations.size()) {
                for (const auto& item : fence->app.fences)
                    if (item->window == destinations[choice.destination]) target = item.get();
            }
            if (!target) return 0;
            if (!choice.references.empty()) {
                files::Paths paths;
                for (const auto& reference : choice.references) paths.emplace_back(reference);
                ImportFiles(*target,paths,choice.mode);
            }
            return 0;
        }
        if (command == refreshId && !fence->portalRoot.empty()) {
            LoadPortal(*fence, fence->listing.folder.empty() ? fence->portalRoot : fence->listing.folder,
                       Navigation::Refresh);
            return 0;
        }
        if (command == backId && fence->historyIndex > 0) {
            LoadPortal(*fence, fence->history[fence->historyIndex - 1], Navigation::Back);
            return 0;
        }
        if (command == forwardId && fence->historyIndex + 1 < fence->history.size()) {
            LoadPortal(*fence, fence->history[fence->historyIndex + 1], Navigation::Forward);
            return 0;
        }
        if (command == upId && !fence->listing.folder.empty() && fence->listing.folder != fence->portalRoot) {
            LoadPortal(*fence, fence->listing.folder.parent_path());
            return 0;
        }
        const auto selected = SendMessageW(fence->list, LB_GETCURSEL, 0, 0);
        if (selected == LB_ERR) {
            break;
        }
        if (command == removeId && fence->portalRoot.empty()) {
            files::Paths managed;
            std::vector<std::wstring> references;
            for (const auto index : selection::Indices(fence->list)) {
                const auto path = ReadItem(fence->list,index);
                if (!path) continue;
                if (!fence->managedFolder.empty() && std::filesystem::path(*path).parent_path() == fence->managedFolder) managed.emplace_back(*path);
                else references.push_back(*path);
            }
            if (!managed.empty()) {
                PWSTR desktop = nullptr;
                if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop,0,nullptr,&desktop))) return 0;
                fence->app.movingFiles = true;
                const auto moved = files::Move(window,managed,desktop);
                fence->app.movingFiles = false;
                CoTaskMemFree(desktop);
                RetargetReferences(fence->app,moved);
                if (!moved.complete) MessageBoxW(window,L"部分文件未移回桌面，未完成的项目保留在围栏内。",L"移出围栏",MB_ICONINFORMATION);
            }
            for (const auto& path : references) {
                fence->desktopItems.erase(path);
                const auto index = SendMessageW(fence->list,LB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(path.c_str()));
                if (index != LB_ERR) SendMessageW(fence->list,LB_DELETESTRING,index,0);
            }
            SaveChanges(*fence);
            SyncDesktopIcons(fence->app);
            InvalidateRect(fence->list,nullptr,FALSE);
            return 0;
        }
        if (command == listId && HIWORD(wParam) == LBN_DBLCLK) {
            std::filesystem::path path;
            if (fence->portalRoot.empty()) {
                if (const auto item = ReadItem(fence->list, selected)) {
                    path = *item;
                }
            } else if (const auto* item = PortalEntry(*fence, selected)) {
                path = fence->listing.folder / item->name;
                if (item->directory) {
                    RecordOpen(*fence, path.native());
                    LoadPortal(*fence, path);
                    return 0;
                }
            }
            if (path.empty()) {
                return 0;
            }
            if (!desktop::OpenReference(window, path.native())) {
                MessageBoxW(window, L"无法打开此项目，请检查原路径。", L"DeskFences", MB_ICONWARNING);
            } else {
                RecordOpen(*fence, path.native());
                if (fence->appearance.sortBy == layout::SortBy::Opened) SortFence(*fence);
            }
            return 0;
        }
        break;
    }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_TAB_CLASSES | ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls)) {
        return 1;
    }
    const struct ComSession {
        HRESULT result = OleInitialize(nullptr);
        ~ComSession() { if (SUCCEEDED(result)) OleUninitialize(); }
    } com;
    if (FAILED(com.result)) {
        return 1;
    }

    auto layoutFile = layout::DefaultFile();
    int argc = 0;
    auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return 1;
    }
    const bool customLayout = argc == 3 && std::wstring_view(argv[1]) == L"--layout" &&
                              std::filesystem::path(argv[2]).is_absolute();
    if (customLayout) {
        layoutFile = argv[2];
    }
    LocalFree(argv);
    if (argc != 1 && !customLayout) {
        return 2;
    }

    // Keep the handle open for the process lifetime.
    HANDLE singleInstance = CreateMutexW(nullptr, FALSE, L"Local\\DeskFences.Prototype");
    if (!singleInstance) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(singleInstance);
        return 0;
    }

    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = FenceProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = fenceClass;
    if (!RegisterClassW(&windowClass)) {
        return 1;
    }

    Application app;
    app.instance = instance;
    app.layoutFile = std::move(layoutFile);
    themes::Load(app.layoutFile);
    app.organizingPlans = organizer::Load(app.layoutFile);
    app.organizerEnabled = organizer::Enabled(app.layoutFile);
    app.pageOptions = pages::Load(app.layoutFile);
    app.iconPages = iconpages::Load(app.layoutFile);
    app.fencesHidden = app.pageOptions.fencesHidden;
    app.desktopMode = app.pageOptions.desktopMode;
    app.pinned = app.pageOptions.pinned;
    app.snap = app.pageOptions.snap;
    if (const auto arranged = desktop::LoadIconAutoArrange(app.layoutFile)) {
        app.autoArrange = *arranged;
        app.autoArrangeKnown = true;
    }
    app.desktopHost = desktop::FindHost();
    app.topology = desktop::ReadTopology();
    RestoreActivePages(app);
    app.peekShortcut.Start(app.layoutFile);
    bool started = true;
    layout::Session session;
    const auto saved = layout::Load(app.layoutFile, session);
    if (saved && !saved->empty()) {
        app.fencesHidden = session.fencesHidden;
        app.desktopMode = session.desktopMode;
        app.pinned = session.pinned;
    }
    if (saved) {
        for (const auto& fence : *saved) {
            if (!CreateFence(app, &fence, showCommand)) {
                started = false;
                break;
            }
        }
    } else {
        started = CreateFence(app, nullptr, showCommand) != nullptr;
    }
    if (started) {
        RefreshTabBars(app);
        WNDCLASSW trayWindow{};
        trayWindow.lpfnWndProc = TrayProc;
        trayWindow.hInstance = instance;
        trayWindow.lpszClassName = trayClass;
        app.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        if (RegisterClassW(&trayWindow)) {
            app.tray = CreateWindowExW(WS_EX_TOOLWINDOW, trayClass, L"DeskFences", WS_POPUP,
                                      0, 0, 0, 0, nullptr, nullptr, instance, &app);
        }
        if (app.tray) {
            CreateTrayIcon(app);
            UpdatePageInput(app);
            desktopSignalWindow = app.tray;
            ReloadSnapshotAutomation(app);
            if (app.autoArrangeKnown) desktop::SetIconAutoArrange(app.autoArrange);
            if (ParkedByEarlierRun(app)) {
                if (app.pageOptions.iconAlign) desktop::SetIconSnap(true);
                desktop::HoldIconSnap(app.layoutFile);
                if (app.pageOptions.iconAlign) desktop::NoteHeldIconSnap(app.layoutFile, true);
                app.iconSnapHeld = true;
            } else {
                desktop::ReleaseIconSnap(app.layoutFile);
                if (app.pageOptions.iconAlign) {
                    desktop::SetIconSnap(true);
                    QuantizeDesktopIcons(app);
                }
            }
            app.foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                nullptr, ForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
            const DWORD process = GetCurrentProcessId();
            app.minimizeHook = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND,
                nullptr, DesktopKept, process, 0, WINEVENT_OUTOFCONTEXT);
            app.cloakHook = SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED,
                nullptr, DesktopKept, process, 0, WINEVENT_OUTOFCONTEXT);
            app.showHook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW,
                nullptr, DesktopKept, 0, 0, WINEVENT_OUTOFCONTEXT);
            StartDesktopVisibility(app);
        }
        SyncDesktopIcons(app);
        ApplyIconPages(app);
        UpdateRuleMonitoring(app);
        // With fences on the desktop, no icon may sit under one. The timer keeps watch; the
        // first look happens once the fences are placed, a moment from now.
        if (app.tray) SetTimer(app.tray, iconFenceTimer, iconFencePoll, nullptr);
        if (!app.fences.empty() && showCommand != SW_HIDE && !CanSwitchPage(app) &&
            std::none_of(app.fences.begin(), app.fences.end(), [](const auto& fence) {
                return IsSelectedFence(*fence) && IsOnCurrentPage(*fence);
            })) {
            const auto& first = **std::find_if(app.fences.begin(), app.fences.end(), [](const auto& fence) {
                return IsSelectedFence(*fence);
            });
            SetActivePage(app, FenceMonitor(first), first.desktopPage);
            RefreshVisibleFences(app);
        }
    }
    MSG message{};
    BOOL result = -1;
    while (started && (result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        // A dialog opened from a fence used to disable Progman and sometimes never
        // turned it back on. The nested dialog loop does not pass through here, so
        // this only repairs the desktop once that dialog has returned.
        ui::ReleaseStuckShell();
        if (app.peekShortcut.Matches(message)) {
            TogglePeek(app);
            continue;
        }
        if (message.message == WM_HOTKEY &&
            (message.wParam == previousPageHotkey || message.wParam == nextPageHotkey)) {
            if (!app.pageOptions.keyboard) continue;
            const auto monitor = CursorMonitor();
            const auto count = PageCount(app,monitor);
            const auto step = message.wParam == nextPageHotkey ? 1 : count - 1;
            SelectDesktopPage(app, monitor, (ActivePage(app, monitor) + step) % count);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_TAB && message.hwnd) {
            const HWND root = GetAncestor(message.hwnd, GA_ROOT);
            if (std::any_of(app.fences.begin(), app.fences.end(),
                    [root](const auto& fence) { return fence->window == root; }) && IsDialogMessageW(root, &message)) {
                continue;
            }
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (!app.iconPages.empty()) iconpages::Save(app.layoutFile, app.iconPages);
    if (!app.fences.empty()) {
        for (const auto& fence : app.fences) {
            if (!IsIconic(fence->window) && !IsZoomed(fence->window)) {
                RECT bounds{};
                if (GetWindowRect(fence->window, &bounds) &&
                    bounds.right > bounds.left && bounds.bottom > bounds.top) {
                    if (fence->rolledUp) {
                        bounds.right = bounds.left + (fence->preferredBounds.right - fence->preferredBounds.left);
                        bounds.bottom = bounds.top + (fence->preferredBounds.bottom - fence->preferredBounds.top);
                    }
                    fence->preferredBounds = bounds;
                    RecordFencePlacement(*fence);
                }
            }
        }
        SaveLayout(app);
        app.pageOptions.fencesHidden = app.fencesHidden;
        app.pageOptions.desktopMode = app.desktopMode;
        app.pageOptions.pinned = app.pinned;
        app.pageOptions.snap = app.snap;
        pages::Save(app.layoutFile, app.pageOptions);
    }
    fence_shell::RestoreIconLayer();
    SyncDesktopIcons(app, true, true);
    if (app.pageMouseHook) UnhookWindowsHookEx(app.pageMouseHook);
    if (app.pageKeyboardHook) UnhookWindowsHookEx(app.pageKeyboardHook);
    pageInput = nullptr;
    if (app.previousPageRegistered) {
        UnregisterHotKey(app.tray, previousPageHotkey);
    }
    if (app.nextPageRegistered) {
        UnregisterHotKey(app.tray, nextPageHotkey);
    }
    if (app.tray) {
        desktop::Unwatch(app.ruleWatches);
        desktopSignalWindow = nullptr;
        KillTimer(app.tray, showDesktopTimer);
        StopDesktopVisibility(app);
        if (app.foregroundHook) UnhookWinEvent(app.foregroundHook);
        if (app.minimizeHook) UnhookWinEvent(app.minimizeHook);
        if (app.cloakHook) UnhookWinEvent(app.cloakHook);
        if (app.showHook) UnhookWinEvent(app.showHook);
        auto icon = TrayIcon(app);
        Shell_NotifyIconW(NIM_DELETE, &icon);
        DestroyWindow(app.tray);
    }
    for (const auto& fence : app.fences) {
        DestroyWindow(fence->window);
    }
    CloseHandle(singleInstance);
    return result < 0 ? 1 : static_cast<int>(message.wParam);
}
