#include "desktop_placement.h"

#include <iostream>

int main() {
    const auto check = [](bool result, const char* message) {
        if (!result) std::cerr << message << '\n';
        return result;
    };
    desktop::Topology one{0, {{nullptr, 11, {0, 0, 1920, 1040}, true}}};
    desktop::Topology two{0, {one.displays.front(), {nullptr, 29, {-1600, 80, 0, 940}, false}}};
    one.identity = desktop::TopologyIdentity(one.displays);
    two.identity = desktop::TopologyIdentity(two.displays);
    const desktop::Placement exterior{{-1430, 220, -1000, 490}, 2};
    std::vector<layout::DisplayPlacement> profiles;
    const auto externalProfile = desktop::RecordPlacement(two, exterior);
    if (!check(externalProfile && externalProfile->display == 29, "Could not record the external monitor.")) return 1;
    desktop::RememberPlacement(profiles, *externalProfile);

    const auto fallback = desktop::ResolvePlacement(one, profiles, exterior, externalProfile);
    bool passed = check(fallback.bounds.left >= 0 && fallback.bounds.right <= 1920 &&
                        fallback.page == 2, "Disconnected monitor left the fence off-screen.");
    const desktop::Placement single{{350, 120, 810, 390}, 1};
    const auto singleProfile = desktop::RecordPlacement(one, single);
    if (!singleProfile) return 1;
    desktop::RememberPlacement(profiles, *singleProfile);
    const auto reconnected = desktop::ResolvePlacement(two, profiles, single, singleProfile);
    passed &= check(EqualRect(&reconnected.bounds, &exterior.bounds) && reconnected.page == exterior.page,
                    "Reconnecting did not restore the external monitor or page.");

    auto changed = two;
    changed.displays = {{nullptr, 29, {1920, 0, 2820, 680}, false}, one.displays.front()};
    changed.identity = desktop::TopologyIdentity(changed.displays);
    const auto relocated = desktop::ResolvePlacement(changed, profiles, single);
    const RECT expected{2090, 140, 2520, 410};
    passed &= check(two.identity == changed.identity && !desktop::SameWorkAreas(two, changed) &&
                    EqualRect(&relocated.bounds, &expected) && relocated.page == 2,
                    "Rearranging or resizing monitors changed the saved monitor identity or offset.");
    changed.displays.front().work = {1920, 0, 2250, 200};
    const auto squeezed = desktop::ResolvePlacement(changed, profiles, single);
    const auto fullSize = desktop::ResolvePlacement(two, profiles, squeezed);
    passed &= check(squeezed.bounds.right <= 2250 && squeezed.bounds.bottom <= 200 &&
                    EqualRect(&fullSize.bounds, &exterior.bounds),
                    "Temporary work-area shrink did not recover the original bounds.");
    const auto sameScreen = desktop::ResolvePlacement(two, {}, single, singleProfile);
    passed &= check(EqualRect(&sameScreen.bounds, &single.bounds) && sameScreen.page == 1,
                    "An unseen topology should retain an available display and its relative placement.");

    for (std::uint64_t index = 1; index <= 10; ++index) {
        desktop::RememberPlacement(profiles, {index, 11, {0, 0, 100, 100}, 0});
    }
    passed &= check(profiles.size() == layout::maxDisplayProfiles &&
                    profiles.front().topology == 3 && profiles.back().topology == 10,
                    "Display profiles should retain the eight most recent combinations.");
    return passed ? 0 : 1;
}
