#pragma once

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace iconpages {
struct Assignment {
    std::wstring id;
    std::uint64_t display = 0;
    std::uint32_t page = 0;
    POINT home{};
};

struct LiveIcon {
    std::wstring id;
    POINT at{};
    bool selected = false;
};

struct Move {
    std::wstring id;
    POINT at{};
};

struct Screen {
    RECT area{};
    POINT park{};
};

struct Monitor {
    std::uint64_t id = 0;
    RECT work{};
    std::uint32_t page = 0;
};

struct ArrangeResult {
    std::vector<Assignment> assignments;
    std::vector<Move> moves;
    // Icons assigned to a page that is not showing. Snap-to-grid drags every one of them
    // back to the first column, so alignment stays off while this is not empty.
    std::vector<std::wstring> parked;
    bool changed = false;
};

struct Taken {
    int moved = 0;
    int kept = 0;
    bool changed = false;
};

struct Spots {
    int total = 0;        // icons on the desktop
    int offScreen = 0;    // of those, the ones outside `screen`
    bool arranged = false;  // the shell lays the icons out itself
    bool snapped = false;   // the shell drags them onto its grid
};

// `ReadLive` without the names, which are the slow part of it. The shell's view is kept
// between calls; one that cannot be read is dropped and the call returns false.
bool ReadSpots(const RECT& screen, Spots& spots);

// Whether the icons are not where the last arrange left `parked` of them off the screen,
// or the shell moves them itself again.
bool Moved(const Spots& spots, int parked);;

// Icons with no assignment stay where they are. An assigned icon is parked off the
// virtual screen while its display is on another page, and put back at `home` on its page.
// Icons listed in keepVisible belong to a fence and are never parked.
// A pile (several icons on the same spot) is not saved as their home, and icons in a pile
// are moved back to the homes they already had.
// `parked` is the list the previous Arrange returned. One of those icons that is on
// screen was dragged back by the shell, not moved by the user: it is parked again
// without taking that spot as its home, and when its page shows it returns to the home
// it had. An icon that was showing keeps the spot the user left it at, unless `keepMoved`
// is false: then it is put back at home. A drop records a real move before that runs, so a
// spot the shell chose (shoving the icon that was already there) does not stick.
ArrangeResult Arrange(std::vector<Assignment> saved, const std::vector<LiveIcon>& live,
    const std::map<std::uint64_t, std::uint32_t>& showing, const Screen& screen,
    const std::vector<std::wstring>& keepVisible, const std::vector<std::wstring>& parked,
    bool revealAll = false, bool keepMoved = true);

// Homes that are the same point on the same monitor and page are given distinct cells.
// Icons that only share a grid cell stay where they are: moving one close to another must
// not shove the one that was there. Icons in keepVisible are left alone. Different pages
// may share a spot.
bool Separate(std::vector<Assignment>& saved, const std::vector<std::wstring>& keepVisible,
    const std::vector<Monitor>& monitors, int cellWidth, int cellHeight);

// `pressed` is where icons were when the drag started (or the home they should keep).
// `dropped` is the icons the user released, at the spots they landed. `origin` is the grid
// origin SnapToGrid uses. A dropped icon whose cell already held another icon goes back to
// where it was pressed. An icon that was not dragged, was on `screen`, and is no longer
// where it was pressed was shoved and goes back too. One pressed off `screen` is parked on
// another page and is left alone.
struct Restored {
    std::wstring id;
    POINT at{};
};
std::vector<Restored> SettleDrop(const std::vector<LiveIcon>& pressed,
    const std::vector<LiveIcon>& dropped, const std::vector<LiveIcon>& now,
    const std::vector<std::wstring>& keepVisible, const RECT& screen,
    int cellWidth, int cellHeight, POINT origin);

// The selected icons join `page` at the spots they are at. One that is parked off `screen`
// is on another page already; it changes page and keeps the home it had.
Taken Take(std::vector<Assignment>& saved, const std::vector<LiveIcon>& live,
    const std::vector<std::wstring>& keepVisible, std::uint64_t display, std::uint32_t page,
    const RECT& screen);

// Icons that have never been assigned stay on page 1 (page index 0) of the monitor
// they sit on. After that first pass, a newly appeared icon joins the monitor's current page.
bool Adopt(std::vector<Assignment>& saved, const std::vector<LiveIcon>& live,
    const std::vector<std::wstring>& keepVisible, const std::vector<Monitor>& monitors,
    const RECT& screen, bool firstPage);

// `icons` are explicit; selection is ignored. Homes are the points in `icons`.
bool Claim(std::vector<Assignment>& saved, const std::vector<LiveIcon>& icons,
    const std::vector<std::wstring>& keepVisible, std::uint64_t display, std::uint32_t page);

// Drops every assignment whose icon the desktop no longer holds. Icons in keepVisible belong
// to a fence, which may have taken them out of the view, and are kept.
bool ForgetMissing(std::vector<Assignment>& saved, const std::vector<LiveIcon>& live,
    const std::vector<std::wstring>& keepVisible);

// 1 when the cursor is in the outer right edge, -1 for the outer left edge, otherwise 0.
// An edge that faces another monitor is not a page edge.
int PageEdge(POINT cursor, const RECT& work, std::span<const RECT> monitors, int margin);

std::vector<Assignment> Load(const std::filesystem::path& layoutFile);
bool Save(const std::filesystem::path& layoutFile, const std::vector<Assignment>& items);

// `total`, when given, is every icon in the view, the unnamed ones included.
bool ReadLive(std::vector<LiveIcon>& icons, int* total = nullptr);
// Nearest point of the shell grid. `origin` is that grid's origin in the same coordinates as
// `at` (the icon list's top-left). `work` only keeps the result inside one monitor: the glyph
// hangs below and to the left of its point, so the last row and column are the ones whose
// glyph clears the work area's edge, not the ones whose point does. One origin for every
// icon, so two of them cannot sit half a row apart.
// `margin` pulls a grid point that sits on the screen edge inward. The glyph is drawn past the
// stored point, so a point on the edge is clipped. Zero leaves the grid unchanged.
POINT SnapToGrid(POINT at, const RECT& work, int cellWidth, int cellHeight, POINT origin,
    POINT margin = {});

// A fence covers the desktop under it, so an icon there is out of sight. An icon whose cell
// meets one of `covered`, or whose glyph hangs past `work` (the taskbar's edge, when the shell
// lets its grid run below it), is moved to the nearest free cell: nearest by grid steps, ties
// going up and left, whose glyph fits inside `work` and meets no covered rectangle and no cell
// in `taken`. Icons in keepVisible are the fence's own and are left alone. The result holds
// only the icons that move. `taken` is filled with every cell an icon ends on, so callers can
// place more without landing two on one cell.
std::vector<Move> ClearOf(const std::vector<LiveIcon>& live, const std::vector<RECT>& covered,
    const RECT& work, int cellWidth, int cellHeight, POINT origin, const POINT& margin,
    const std::vector<std::wstring>& keepVisible, std::vector<POINT>& taken);
bool MoveTo(const std::vector<Move>& moves);
}
