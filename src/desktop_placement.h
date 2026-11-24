#pragma once

#include "layout.h"

namespace desktop {
struct Display {
    HMONITOR handle = nullptr;
    std::uint64_t identity = 0;
    RECT work{};
    bool primary = false;
    // Monitor pixels, not the work area. A taskbar change keeps this layout;
    // a different resolution (including a remote session) gets its own.
    SIZE resolution{};
};

struct Topology {
    std::uint64_t identity = 0;
    std::vector<Display> displays;
};

struct Placement {
    RECT bounds{};
    std::uint32_t page = 0;
};

Topology ReadTopology();
std::uint64_t TopologyIdentity(const std::vector<Display>& displays);
bool SameWorkAreas(const Topology& left, const Topology& right);
std::optional<layout::DisplayPlacement> RecordPlacement(const Topology& topology, Placement placement);
const layout::DisplayPlacement* FindPlacement(const Topology& topology,
                                             const std::vector<layout::DisplayPlacement>& profiles);
Placement ResolvePlacement(const Topology& topology, const std::vector<layout::DisplayPlacement>& profiles,
                           Placement fallback, const std::optional<layout::DisplayPlacement>& previous = {});
void RememberPlacement(std::vector<layout::DisplayPlacement>& profiles, layout::DisplayPlacement placement);
}
