#include "icon_pages.h"
#include "desktop.h"
#include "storage.h"

#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <string_view>

namespace iconpages {
namespace {
constexpr std::uint32_t magic = 0x31475049;
constexpr std::size_t maxIcons = 4096;
constexpr std::size_t maxIdBytes = 1024;

std::filesystem::path File(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-icon-pages.bin");
}

bool SameId(std::wstring_view left, std::wstring_view right) {
    return CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
        right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

bool Listed(const std::vector<std::wstring>& ids, std::wstring_view id) {
    return std::any_of(ids.begin(), ids.end(), [&](const std::wstring& item) { return SameId(item, id); });
}

std::vector<Assignment>::iterator Find(std::vector<Assignment>& items, std::wstring_view id) {
    return std::find_if(items.begin(), items.end(), [&](const Assignment& item) { return SameId(item.id, id); });
}

bool OnScreen(POINT point, const RECT& area) {
    return point.x >= area.left && point.x < area.right && point.y >= area.top && point.y < area.bottom;
}

bool SameSpot(POINT left, POINT right) {
    return left.x == right.x && left.y == right.y;
}

bool Piled(const std::vector<LiveIcon>& live, std::wstring_view id, POINT at,
    const std::vector<std::wstring>& keepVisible) {
    int count = 0;
    for (const auto& icon : live) {
        if (icon.id.empty() || Listed(keepVisible, icon.id) || !SameSpot(icon.at, at)) continue;
        if (++count > 1) return true;
    }
    (void)id;
    return false;
}

std::optional<std::string> Narrow(std::wstring_view text) {
    if (text.empty()) return std::string();
    if (text.size() > maxIdBytes || text.find(L'\0') != text.npos) return std::nullopt;
    const int written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (written <= 0) return std::nullopt;
    std::string out(written, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
            static_cast<int>(text.size()), out.data(), written, nullptr, nullptr)) return std::nullopt;
    return out;
}

std::optional<std::wstring> Widen(std::string_view text) {
    if (text.empty() || text.size() > maxIdBytes * 4 || text.find('\0') != text.npos) return std::nullopt;
    const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0);
    if (written <= 0) return std::nullopt;
    std::wstring out(written, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
            static_cast<int>(text.size()), out.data(), written)) return std::nullopt;
    return out;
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
}

POINT SnapToGrid(POINT at, const RECT& work, int cellWidth, int cellHeight, POINT origin) {
    cellWidth = std::max(cellWidth, 32);
    cellHeight = std::max(cellHeight, 32);
    if (work.right - work.left < cellWidth || work.bottom - work.top < cellHeight) return at;
    const auto cell = [](LONG value, LONG originValue, int step) {
        const double count = static_cast<double>(value - originValue) / step;
        return originValue + static_cast<LONG>(std::llround(count)) * step;
    };
    POINT snapped{cell(at.x, origin.x, cellWidth), cell(at.y, origin.y, cellHeight)};
    const auto nudge = [](LONG value, LONG low, LONG high, int step) {
        if (value < low) value += ((low - value + step - 1) / step) * step;
        if (value > high) value -= ((value - high + step - 1) / step) * step;
        return value;
    };
    snapped.x = nudge(snapped.x, work.left, work.right - 1, cellWidth);
    snapped.y = nudge(snapped.y, work.top, work.bottom - 1, cellHeight);
    return snapped;
}

ArrangeResult Arrange(std::vector<Assignment> saved, const std::vector<LiveIcon>& live,
    const std::map<std::uint64_t, std::uint32_t>& showing, const Screen& screen,
    const std::vector<std::wstring>& keepVisible, const std::vector<std::wstring>& parked,
    bool revealAll) {
    ArrangeResult result;
    result.assignments = std::move(saved);
    int slot = 0;
    for (const auto& icon : live) {
        if (icon.id.empty() || Listed(keepVisible, icon.id)) continue;
        const auto found = Find(result.assignments, icon.id);
        if (found == result.assignments.end()) continue;
        const auto page = showing.find(found->display);
        const auto now = page == showing.end() ? 0u : page->second;
        const bool show = revealAll || now == found->page;
        const bool on = OnScreen(icon.at, screen.area);
        if (show) {
            // Several icons snapped onto one cell are not a layout the user chose, and
            // neither is the spot the shell dragged a parked icon back to.
            const bool stray = on && Listed(parked, icon.id);
            if ((stray || !on || Piled(live, icon.id, icon.at, keepVisible)) &&
                !SameSpot(icon.at, found->home))
                result.moves.push_back({icon.id, found->home});
            else if (on && !SameSpot(icon.at, found->home)) {
                // The user moved this icon while its page was showing. Keep the spot they left it on.
                found->home = icon.at;
                result.changed = true;
            }
            continue;
        }
        result.parked.push_back(icon.id);
        if (!on) continue;
        if (!Listed(parked, icon.id) && !Piled(live, icon.id, icon.at, keepVisible) &&
            !SameSpot(found->home, icon.at)) {
            found->home = icon.at;
            result.changed = true;
        }
        result.moves.push_back({icon.id, {screen.park.x - slot * 24, screen.park.y}});
        ++slot;
    }
    return result;
}

bool Separate(std::vector<Assignment>& saved, const std::vector<std::wstring>& keepVisible,
    const std::vector<Monitor>& monitors, int cellWidth, int cellHeight) {
    cellWidth = std::max(cellWidth, 32);
    cellHeight = std::max(cellHeight, 32);
    bool changed = false;
    for (const auto& monitor : monitors) {
        if (!monitor.id || monitor.work.right - monitor.work.left < cellWidth ||
            monitor.work.bottom - monitor.work.top < cellHeight) continue;
        const int columns = std::max(static_cast<int>((monitor.work.right - monitor.work.left) / cellWidth), 1);
        const int rows = std::max(static_cast<int>((monitor.work.bottom - monitor.work.top) / cellHeight), 1);
        for (std::uint32_t page = 0; page < 64; ++page) {
            std::vector<Assignment*> pile;
            for (auto& item : saved) {
                if (item.display != monitor.id || item.page != page || Listed(keepVisible, item.id)) continue;
                if (!OnScreen(item.home, monitor.work)) continue;
                pile.push_back(&item);
            }
            if (pile.size() < 2) continue;
            std::sort(pile.begin(), pile.end(), [](const Assignment* left, const Assignment* right) {
                if (left->home.x != right->home.x) return left->home.x < right->home.x;
                if (left->home.y != right->home.y) return left->home.y < right->home.y;
                return CompareStringOrdinal(left->id.c_str(), -1, right->id.c_str(), -1, TRUE) == CSTR_LESS_THAN;
            });
            std::vector<bool> used(static_cast<std::size_t>(columns * rows), false);
            const auto indexOf = [&](POINT point) {
                const int column = std::clamp(static_cast<int>((point.x - monitor.work.left) / cellWidth), 0, columns - 1);
                const int row = std::clamp(static_cast<int>((point.y - monitor.work.top) / cellHeight), 0, rows - 1);
                return row * columns + column;
            };
            const auto cellOf = [&](int index) {
                return POINT{monitor.work.left + (index % columns) * cellWidth,
                    monitor.work.top + (index / columns) * cellHeight};
            };
            std::vector<Assignment*> waiting;
            for (auto* item : pile) {
                const int index = indexOf(item->home);
                if (!used[static_cast<std::size_t>(index)]) used[static_cast<std::size_t>(index)] = true;
                else waiting.push_back(item);
            }
            for (auto* item : waiting) {
                const int start = indexOf(item->home);
                int chosen = -1;
                for (int step = 1; step < columns * rows && chosen < 0; ++step) {
                    const int down = start + (step / 2 + step % 2) * (step % 2 ? 1 : -1);
                    if (down >= 0 && down < columns * rows && !used[static_cast<std::size_t>(down)]) chosen = down;
                }
                if (chosen < 0) break;
                used[static_cast<std::size_t>(chosen)] = true;
                const POINT cell = cellOf(chosen);
                if (SameSpot(item->home, cell)) continue;
                item->home = cell;
                changed = true;
            }
        }
    }
    return changed;
}

Taken Take(std::vector<Assignment>& saved, const std::vector<LiveIcon>& live,
    const std::vector<std::wstring>& keepVisible, std::uint64_t display, std::uint32_t page,
    const RECT& screen) {
    Taken taken;
    if (!display || page >= 64) return taken;
    for (const auto& icon : live) {
        if (!icon.selected || icon.id.empty()) continue;
        if (Listed(keepVisible, icon.id)) {
            ++taken.kept;
            continue;
        }
        auto found = Find(saved, icon.id);
        // A parked icon still reports a spot, far off the virtual screen. That is where the
        // user left it on its own page, not a home on this one.
        if (!OnScreen(icon.at, screen)) {
            if (found == saved.end()) continue;
            if (found->display != display || found->page != page) {
                found->display = display;
                found->page = page;
                taken.changed = true;
            }
            ++taken.moved;
            continue;
        }
        if (found == saved.end()) {
            saved.push_back({icon.id, display, page, icon.at});
            ++taken.moved;
            taken.changed = true;
            continue;
        }
        if (found->display != display || found->page != page ||
            found->home.x != icon.at.x || found->home.y != icon.at.y) {
            found->display = display;
            found->page = page;
            found->home = icon.at;
            taken.changed = true;
        }
        ++taken.moved;
    }
    return taken;
}

bool Adopt(std::vector<Assignment>& saved, const std::vector<LiveIcon>& live,
    const std::vector<std::wstring>& keepVisible, const std::vector<Monitor>& monitors,
    const RECT& screen, bool firstPage) {
    if (monitors.empty()) return false;
    bool changed = false;
    for (const auto& icon : live) {
        if (icon.id.empty() || Listed(keepVisible, icon.id) || !OnScreen(icon.at, screen)) continue;
        if (Find(saved, icon.id) != saved.end()) continue;
        const Monitor* place = nullptr;
        for (const auto& monitor : monitors) {
            if (!monitor.id) continue;
            if (icon.at.x >= monitor.work.left && icon.at.x < monitor.work.right &&
                icon.at.y >= monitor.work.top && icon.at.y < monitor.work.bottom) {
                place = &monitor;
                break;
            }
        }
        if (!place) continue;
        const auto page = firstPage ? 0u : place->page;
        if (page >= 64) continue;
        saved.push_back({icon.id, place->id, page, icon.at});
        changed = true;
    }
    return changed;
}

bool Claim(std::vector<Assignment>& saved, const std::vector<LiveIcon>& icons,
    const std::vector<std::wstring>& keepVisible, std::uint64_t display, std::uint32_t page) {
    if (!display || page >= 64) return false;
    bool changed = false;
    for (const auto& icon : icons) {
        if (icon.id.empty() || Listed(keepVisible, icon.id)) continue;
        auto found = Find(saved, icon.id);
        if (found == saved.end()) {
            saved.push_back({icon.id, display, page, icon.at});
            changed = true;
            continue;
        }
        if (found->display != display || found->page != page ||
            found->home.x != icon.at.x || found->home.y != icon.at.y) {
            found->display = display;
            found->page = page;
            found->home = icon.at;
            changed = true;
        }
    }
    return changed;
}

int PageEdge(POINT cursor, const RECT& work, std::span<const RECT> monitors, int margin) {
    if (margin < 1 || work.right <= work.left || work.bottom <= work.top) return 0;
    if (cursor.y < work.top || cursor.y >= work.bottom) return 0;
    const auto facesMonitor = [&](POINT beyond) {
        for (const auto& monitor : monitors) {
            if (beyond.x >= monitor.left && beyond.x < monitor.right &&
                beyond.y >= monitor.top && beyond.y < monitor.bottom) return true;
        }
        return false;
    };
    if (cursor.x >= work.right - margin && cursor.x < work.right &&
        !facesMonitor({work.right + 1, cursor.y})) return 1;
    if (cursor.x >= work.left && cursor.x < work.left + margin &&
        !facesMonitor({work.left - 1, cursor.y})) return -1;
    return 0;
}

std::vector<Assignment> Load(const std::filesystem::path& layoutFile) {
    if (layoutFile.empty()) return {};
    std::ifstream input(File(layoutFile), std::ios::binary);
    std::uint32_t kind = 0;
    std::uint32_t count = 0;
    if (!input.read(reinterpret_cast<char*>(&kind), sizeof(kind)) || kind != magic ||
        !input.read(reinterpret_cast<char*>(&count), sizeof(count)) || count > maxIcons) return {};
    std::vector<Assignment> items;
    items.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        Assignment item;
        std::uint32_t bytes = 0;
        if (!input.read(reinterpret_cast<char*>(&item.display), sizeof(item.display)) ||
            !input.read(reinterpret_cast<char*>(&item.page), sizeof(item.page)) ||
            !input.read(reinterpret_cast<char*>(&item.home), sizeof(item.home)) ||
            !input.read(reinterpret_cast<char*>(&bytes), sizeof(bytes)) ||
            !item.display || item.page >= 64 || bytes == 0 || bytes > maxIdBytes * 4) return {};
        std::string encoded(bytes, '\0');
        if (!input.read(encoded.data(), static_cast<std::streamsize>(encoded.size()))) return {};
        auto id = Widen(encoded);
        if (!id || id->empty()) return {};
        item.id = std::move(*id);
        if (Find(items, item.id) != items.end()) return {};
        items.push_back(std::move(item));
    }
    return input.peek() == std::char_traits<char>::eof() ? items : std::vector<Assignment>{};
}

bool Save(const std::filesystem::path& layoutFile, const std::vector<Assignment>& items) {
    if (layoutFile.empty() || items.size() > maxIcons) return false;
    std::vector<std::string> encoded;
    encoded.reserve(items.size());
    for (const auto& item : items) {
        if (!item.display || item.page >= 64) return false;
        auto text = Narrow(item.id);
        if (!text || text->empty()) return false;
        encoded.push_back(std::move(*text));
    }
    return storage::WriteAtomically(File(layoutFile), [&](std::ostream& output) {
        const auto count = static_cast<std::uint32_t>(items.size());
        output.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
        output.write(reinterpret_cast<const char*>(&count), sizeof(count));
        for (std::size_t index = 0; index < items.size(); ++index) {
            const auto bytes = static_cast<std::uint32_t>(encoded[index].size());
            output.write(reinterpret_cast<const char*>(&items[index].display), sizeof(items[index].display));
            output.write(reinterpret_cast<const char*>(&items[index].page), sizeof(items[index].page));
            output.write(reinterpret_cast<const char*>(&items[index].home), sizeof(items[index].home));
            output.write(reinterpret_cast<const char*>(&bytes), sizeof(bytes));
            output.write(encoded[index].data(), static_cast<std::streamsize>(encoded[index].size()));
        }
    });
}

bool ReadLive(std::vector<LiveIcon>& icons, int* total) {
    icons.clear();
    const HWND list = desktop::FindIconList();
    if (!list) return false;
    return WithDesktopView([&](IFolderView2& folder) {
        IShellFolder* shell = nullptr;
        if (FAILED(folder.GetFolder(IID_PPV_ARGS(&shell))) || !shell) return false;
        int count = 0;
        if (FAILED(folder.ItemCount(SVGIO_ALLVIEW, &count)) || count < 0) {
            shell->Release();
            return false;
        }
        if (total) *total = count;
        icons.reserve(static_cast<std::size_t>(std::min(count, 4096)));
        for (int index = 0; index < count && index < 4096; ++index) {
            PITEMID_CHILD child = nullptr;
            if (FAILED(folder.Item(index, &child)) || !child) continue;
            auto id = NameOf(*shell, child);
            POINT at{};
            const bool positioned = !id.empty() && SUCCEEDED(folder.GetItemPosition(child, &at));
            DWORD state = 0;
            const bool selected = SUCCEEDED(folder.GetSelectionState(child, &state)) &&
                (state & SVSI_SELECT) != 0;
            ILFree(child);
            if (!positioned) continue;
            ClientToScreen(list, &at);
            icons.push_back({std::move(id), at, selected});
        }
        shell->Release();
        return true;
    });
}

// The shell's view of the desktop, kept between the quick checks: looking it up costs
// almost as much as a check. It is dropped when the shell stops answering, when the icon
// list is another window, and now and then in case the shell changed views.
IFolderView2* keptView = nullptr;
HWND keptList = nullptr;
ULONGLONG keptAt = 0;

void DropKeptView() {
    if (keptView) keptView->Release();
    keptView = nullptr;
}

bool ReadSpots(const RECT& screen, Spots& spots) {
    const HWND list = desktop::FindIconList();
    if (!list) return false;
    if (keptView && (list != keptList || GetTickCount64() - keptAt > 5000)) DropKeptView();
    if (!keptView) {
        WithDesktopView([](IFolderView2& folder) {
            folder.AddRef();
            keptView = &folder;
            return true;
        });
        if (!keptView) return false;
        keptList = list;
        keptAt = GetTickCount64();
    }
    int count = 0;
    if (FAILED(keptView->ItemCount(SVGIO_ALLVIEW, &count)) || count < 0 || count > 4096) {
        DropKeptView();
        return false;
    }
    Spots read;
    read.total = count;
    for (int index = 0; index < count; ++index) {
        PITEMID_CHILD child = nullptr;
        POINT at{};
        const bool positioned = SUCCEEDED(keptView->Item(index, &child)) && child &&
            SUCCEEDED(keptView->GetItemPosition(child, &at));
        ILFree(child);
        if (!positioned) {
            DropKeptView();
            return false;
        }
        ClientToScreen(list, &at);
        if (!OnScreen(at, screen)) ++read.offScreen;
    }
    DWORD flags = 0;
    if (FAILED(keptView->GetCurrentFolderFlags(&flags))) {
        DropKeptView();
        return false;
    }
    read.arranged = (flags & FWF_AUTOARRANGE) != 0;
    read.snapped = (flags & FWF_SNAPTOGRID) != 0;
    spots = read;
    return true;
}

bool Moved(const Spots& spots, int parked) {
    return spots.arranged || spots.snapped || spots.offScreen != parked;
}

bool MoveTo(const std::vector<Move>& moves) {
    if (moves.empty()) return true;
    const HWND list = desktop::FindIconList();
    if (!list) return false;
    return WithDesktopView([&](IFolderView2& folder) {
        IShellFolder* shell = nullptr;
        if (FAILED(folder.GetFolder(IID_PPV_ARGS(&shell))) || !shell) return false;
        int count = 0;
        if (FAILED(folder.ItemCount(SVGIO_ALLVIEW, &count)) || count <= 0) {
            shell->Release();
            return false;
        }
        std::vector<std::pair<std::wstring, PITEMID_CHILD>> found;
        found.reserve(static_cast<std::size_t>(std::min(count, 4096)));
        for (int index = 0; index < count && index < 4096; ++index) {
            PITEMID_CHILD child = nullptr;
            if (FAILED(folder.Item(index, &child)) || !child) continue;
            auto id = NameOf(*shell, child);
            if (id.empty()) {
                ILFree(child);
                continue;
            }
            found.push_back({std::move(id), child});
        }
        shell->Release();
        std::vector<PCUITEMID_CHILD> pidls;
        std::vector<POINT> points;
        for (const auto& move : moves) {
            const auto icon = std::find_if(found.begin(), found.end(), [&](const auto& item) {
                return SameId(item.first, move.id);
            });
            if (icon == found.end()) continue;
            POINT at = move.at;
            ScreenToClient(list, &at);
            pidls.push_back(icon->second);
            points.push_back(at);
        }
        const bool moved = pidls.empty() || SUCCEEDED(folder.SelectAndPositionItems(
            static_cast<UINT>(pidls.size()), pidls.data(), points.data(), SVSI_POSITIONITEM));
        for (const auto& icon : found) ILFree(icon.second);
        return moved;
    });
}
}
