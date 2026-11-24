#include "desktop_placement.h"

#include <algorithm>
#include <map>
#include <string_view>

namespace desktop {
namespace {
constexpr std::uint64_t hashSeed = 14695981039346656037ull;
constexpr std::uint64_t hashPrime = 1099511628211ull;

std::uint64_t HashName(std::wstring_view value) {
    std::uint64_t result = hashSeed;
    for (auto character : value) {
        if (character >= L'A' && character <= L'Z') character += L'a' - L'A';
        result = (result ^ static_cast<std::uint64_t>(character)) * hashPrime;
    }
    return result ? result : 1;
}

std::uint64_t FoldIdentities(std::vector<std::uint64_t> values) {
    std::sort(values.begin(), values.end());
    std::uint64_t result = hashSeed;
    for (const auto value : values) {
        result = (result ^ value) * hashPrime;
    }
    return result ? result : 1;
}

using DeviceMap = std::map<std::wstring, std::vector<std::uint64_t>>;

DeviceMap GetMonitorDevices() {
    constexpr UINT flags = QDC_ONLY_ACTIVE_PATHS;
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(flags, &pathCount, &modeCount) != ERROR_SUCCESS ||
            pathCount > 512 || modeCount > 4096) {
            break;
        }
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG status = QueryDisplayConfig(flags, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (status == ERROR_INSUFFICIENT_BUFFER) continue;
        if (status != ERROR_SUCCESS) break;
        DeviceMap devices;
        for (UINT index = 0; index < pathCount; ++index) {
            const auto& path = paths[index];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source),
                             path.sourceInfo.adapterId, path.sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target),
                             path.targetInfo.adapterId, path.targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
                DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS && target.monitorDevicePath[0]) {
                devices[source.viewGdiDeviceName].push_back(HashName(target.monitorDevicePath));
            }
        }
        return devices;
    }
    return {};
}

struct DisplayEnumeration {
    Topology& topology;
    const DeviceMap& devices;
};

BOOL CALLBACK AddDisplay(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
    auto& state = *reinterpret_cast<DisplayEnumeration*>(context);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&info))) {
        const auto found = state.devices.find(info.szDevice);
        const auto identity = found == state.devices.end() ? HashName(info.szDevice) : FoldIdentities(found->second);
        const SIZE resolution{info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top};
        state.topology.displays.push_back({monitor, identity, info.rcWork,
                                           (info.dwFlags & MONITORINFOF_PRIMARY) != 0, resolution});
    }
    return TRUE;
}

const Display* FindDisplay(const Topology& topology, std::uint64_t identity) {
    const auto found = std::find_if(topology.displays.begin(), topology.displays.end(),
        [identity](const Display& display) { return display.identity == identity; });
    return found == topology.displays.end() ? nullptr : &*found;
}

const Display* ClosestDisplay(const Topology& topology, const RECT& rect) {
    const Display* best = nullptr;
    std::int64_t bestArea = -1, bestDistance = 0;
    const auto x = (static_cast<std::int64_t>(rect.left) + rect.right) / 2;
    const auto y = (static_cast<std::int64_t>(rect.top) + rect.bottom) / 2;
    for (const auto& display : topology.displays) {
        const RECT work = display.work;
        const auto width = std::max<std::int64_t>(0,
            static_cast<std::int64_t>(std::min(rect.right, work.right)) - std::max(rect.left, work.left));
        const auto height = std::max<std::int64_t>(0,
            static_cast<std::int64_t>(std::min(rect.bottom, work.bottom)) - std::max(rect.top, work.top));
        const auto area = width * height;
        const auto distance = std::max({static_cast<std::int64_t>(work.left) - x, x - work.right, std::int64_t{0}}) +
                              std::max({static_cast<std::int64_t>(work.top) - y, y - work.bottom, std::int64_t{0}});
        if (area > bestArea || (area == bestArea && (distance < bestDistance ||
            (distance == bestDistance && display.primary)))) {
            best = &display;
            bestArea = area;
            bestDistance = distance;
        }
    }
    return best;
}

RECT Clamp(const RECT& rect, const RECT& work) {
    const LONG width = std::min(rect.right - rect.left, work.right - work.left);
    const LONG height = std::min(rect.bottom - rect.top, work.bottom - work.top);
    const LONG x = std::clamp(rect.left, work.left, work.right - width);
    const LONG y = std::clamp(rect.top, work.top, work.bottom - height);
    return {x, y, x + width, y + height};
}

Placement OnDisplay(const layout::DisplayPlacement& saved, const Display& display) {
    RECT rect = saved.relativeBounds;
    OffsetRect(&rect, display.work.left, display.work.top);
    return {Clamp(rect, display.work), saved.page};
}

std::uint64_t Mix(std::uint64_t value, std::uint64_t extra) {
    const auto mixed = (value ^ extra) * hashPrime;
    return mixed ? mixed : 1;
}
}

std::uint64_t TopologyIdentity(const std::vector<Display>& displays) {
    if (displays.empty()) return 0;
    std::vector<std::uint64_t> identities;
    identities.reserve(displays.size());
    for (const auto& display : displays) {
        const auto width = static_cast<std::uint64_t>(static_cast<std::uint32_t>(display.resolution.cx));
        const auto height = static_cast<std::uint64_t>(static_cast<std::uint32_t>(display.resolution.cy));
        identities.push_back(Mix(Mix(display.identity, width), height));
    }
    return FoldIdentities(std::move(identities));
}

Topology ReadTopology() {
    Topology topology;
    const auto devices = GetMonitorDevices();
    DisplayEnumeration enumeration{topology, devices};
    EnumDisplayMonitors(nullptr, nullptr, AddDisplay, reinterpret_cast<LPARAM>(&enumeration));
    topology.identity = TopologyIdentity(topology.displays);
    return topology;
}

bool SameWorkAreas(const Topology& left, const Topology& right) {
    if (left.identity != right.identity || left.displays.size() != right.displays.size()) return false;
    return std::all_of(left.displays.begin(), left.displays.end(), [&right](const Display& display) {
        const auto* other = FindDisplay(right, display.identity);
        return other && other->handle == display.handle && other->primary == display.primary &&
               EqualRect(&other->work, &display.work);
    });
}

std::optional<layout::DisplayPlacement> RecordPlacement(const Topology& topology, Placement placement) {
    const auto* display = ClosestDisplay(topology, placement.bounds);
    if (!display || !topology.identity) return std::nullopt;
    RECT relative = Clamp(placement.bounds, display->work);
    OffsetRect(&relative, -display->work.left, -display->work.top);
    return layout::DisplayPlacement{topology.identity, display->identity, relative, placement.page};
}

const layout::DisplayPlacement* FindPlacement(const Topology& topology,
                                             const std::vector<layout::DisplayPlacement>& profiles) {
    const auto matching = std::find_if(profiles.begin(), profiles.end(),
        [&topology](const auto& profile) { return profile.topology == topology.identity; });
    return matching == profiles.end() ? nullptr : &*matching;
}

Placement ResolvePlacement(const Topology& topology, const std::vector<layout::DisplayPlacement>& profiles,
                           Placement fallback, const std::optional<layout::DisplayPlacement>& previous) {
    if (const auto* matching = FindPlacement(topology, profiles)) {
        if (const auto* display = FindDisplay(topology, matching->display)) return OnDisplay(*matching, *display);
    }
    if (previous) {
        if (const auto* display = FindDisplay(topology, previous->display)) return OnDisplay(*previous, *display);
    }
    if (const auto* display = ClosestDisplay(topology, fallback.bounds)) {
        fallback.bounds = Clamp(fallback.bounds, display->work);
    }
    return fallback;
}

void RememberPlacement(std::vector<layout::DisplayPlacement>& profiles, layout::DisplayPlacement placement) {
    std::erase_if(profiles, [&placement](const auto& item) { return item.topology == placement.topology; });
    if (profiles.size() >= layout::maxDisplayProfiles) profiles.erase(profiles.begin());
    profiles.push_back(placement);
}
}
