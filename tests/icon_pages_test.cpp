#include "icon_pages.h"

#include <filesystem>
#include <iostream>
#include <string>

int main() {
    const auto check = [](bool result, const char* message) {
        if (!result) std::cerr << message << '\n';
        return result;
    };
    std::vector<iconpages::LiveIcon> live{
        {L"C:\\Desktop\\stay.lnk", {40, 40}, false},
        {L"C:\\Desktop\\away.lnk", {140, 40}, true},
        {L"C:\\Desktop\\fenced.lnk", {240, 40}, true},
    };
    const iconpages::Screen screen{{0, 0, 1920, 1080}, {-4000, -4000}};
    std::vector<iconpages::Assignment> saved;
    const auto taken = iconpages::Take(saved, live, {L"c:\\desktop\\fenced.lnk"}, 11, 2, screen.area);
    bool passed = check(taken.moved == 1 && taken.kept == 1 && saved.size() == 1 &&
        saved.front().page == 2 && saved.front().home.x == 140, "selected icon was not assigned");
    // The shell can still report a parked icon as selected. Its page changes, its home does not.
    live[1].at = {-4000, -4000};
    const auto reparked = iconpages::Take(saved, live, {L"c:\\desktop\\fenced.lnk"}, 11, 0, screen.area);
    passed &= check(reparked.moved == 1 && saved.size() == 1 && saved.front().page == 0 &&
        saved.front().home.x == 140 && saved.front().home.y == 40,
        "a parked icon took its parking spot as its home");
    live[1].at = {140, 40};
    saved.front().page = 2;
    const auto hidden = iconpages::Arrange(saved, live, {{11, 0}}, screen, {L"C:\\Desktop\\fenced.lnk"}, {});
    passed &= check(hidden.moves.size() == 1 && hidden.moves.front().at.x == -4000 &&
        hidden.assignments.front().home.x == 140 && hidden.parked.size() == 1,
        "off-page icon was not parked");
    live[1].at = hidden.moves.front().at;
    const auto shown = iconpages::Arrange(hidden.assignments, live, {{11, 2}}, screen, {}, hidden.parked);
    passed &= check(shown.moves.size() == 1 && shown.moves.front().at.x == 140 &&
        shown.moves.front().at.y == 40 && shown.parked.empty(),
        "returning to the page did not restore the icon");
    live[1].at = {-4000, -4000};
    const auto revealed = iconpages::Arrange(shown.assignments, live, {{11, 0}}, screen, {}, shown.parked, true);
    passed &= check(revealed.moves.size() == 1 && revealed.moves.front().at.x == 140 &&
        revealed.moves.front().at.y == 40 && revealed.parked.empty(),
        "turning pages off did not restore the icon");

    // The shell drags a parked icon back onto the first column once alignment returns.
    live[1].at = {11, 105};
    const auto yanked = iconpages::Arrange(shown.assignments, live, {{11, 0}}, screen, {}, hidden.parked);
    passed &= check(!yanked.changed && yanked.assignments.front().home.x == 140 &&
        yanked.assignments.front().home.y == 40 && yanked.parked.size() == 1 &&
        yanked.moves.size() == 1 && yanked.moves.front().at.x == -4000,
        "a dragged-back parked icon took the first column as its home");
    const auto reclaimed = iconpages::Arrange(yanked.assignments, live, {{11, 2}}, screen, {}, yanked.parked);
    passed &= check(!reclaimed.changed && reclaimed.parked.empty() && reclaimed.moves.size() == 1 &&
        reclaimed.moves.front().at.x == 140 && reclaimed.moves.front().at.y == 40,
        "a dragged-back parked icon did not go back to its home");
    live[1].at = {500, 300};
    const auto moved = iconpages::Arrange(hidden.assignments, live, {{11, 0}}, screen, {}, {});
    passed &= check(moved.changed && moved.assignments.front().home.x == 500 &&
        moved.assignments.front().home.y == 300 && moved.parked.size() == 1,
        "an icon moved while its page showed lost its new spot");

    const auto file = std::filesystem::current_path() /
        (L"icon-pages-test-" + std::to_wstring(GetCurrentProcessId()) + L".bin");
    const auto written = file.parent_path() / (file.stem().native() + L"-icon-pages.bin");
    std::error_code error;
    std::filesystem::remove(written, error);
    passed &= check(iconpages::Save(file, saved) && iconpages::Load(file).size() == 1 &&
        iconpages::Load(file).front().id == saved.front().id, "icon page file did not round trip");
    std::filesystem::remove(written, error);

    std::vector<iconpages::Assignment> fresh;
    std::vector<iconpages::LiveIcon> desktop{
        {L"C:\\Desktop\\a.lnk", {40, 40}, false},
        {L"C:\\Desktop\\b.lnk", {90, 40}, true},
    };
    const std::vector<iconpages::Monitor> monitors{{11, {0, 0, 1920, 1080}, 2}};
    passed &= check(iconpages::Adopt(fresh, desktop, {}, monitors, screen.area, true) &&
        fresh.size() == 2 && fresh[0].page == 0 && fresh[1].page == 0,
        "existing icons were not kept on the first page");
    const auto other = iconpages::Arrange(fresh, desktop, {{11, 1}}, screen, {}, {});
    passed &= check(other.moves.size() == 2, "the first page's icons stayed on another page");
    desktop.push_back({L"C:\\Desktop\\new.txt", {400, 80}, false});
    passed &= check(iconpages::Adopt(fresh, desktop, {}, monitors, screen.area, false) &&
        fresh.size() == 3 && fresh.back().page == 2 && fresh.front().page == 0,
        "a new icon did not join the current page");
    passed &= check(iconpages::Claim(fresh, {{L"C:\\Desktop\\a.lnk", {500, 80}, true}}, {}, 11, 3) &&
        fresh.front().page == 3 && fresh.front().home.x == 500,
        "dragging an icon did not claim the target page");

    const RECT work{0, 0, 1920, 1080};
    const std::vector<RECT> alone{work};
    const RECT beside{1920, 0, 3840, 1080};
    const std::vector<RECT> paired{work, beside};
    passed &= check(iconpages::PageEdge({1900, 200}, work, alone, 32) == 1 &&
        iconpages::PageEdge({10, 200}, work, alone, 32) == -1 &&
        iconpages::PageEdge({400, 200}, work, alone, 32) == 0 &&
        iconpages::PageEdge({1900, 200}, work, paired, 32) == 0 &&
        iconpages::PageEdge({3820, 200}, beside, paired, 32) == 1 &&
        iconpages::PageEdge({10, 200}, work, paired, 32) == -1,
        "page edges do not follow the outer sides of the desktop");

    std::vector<iconpages::Assignment> piled{
        {L"C:\\Desktop\\one.lnk", 11, 0, {200, 40}},
        {L"C:\\Desktop\\two.lnk", 11, 0, {300, 40}},
    };
    const std::vector<iconpages::LiveIcon> stacked{
        {L"C:\\Desktop\\one.lnk", {11, 2}, false},
        {L"C:\\Desktop\\two.lnk", {11, 2}, false},
    };
    const auto kept = iconpages::Arrange(piled, stacked, {{11, 0}}, screen, {}, {});
    passed &= check(!kept.changed && kept.moves.size() == 2 &&
        kept.moves[0].at.x == 200 && kept.moves[0].at.y == 40 &&
        kept.moves[1].at.x == 300 && kept.moves[1].at.y == 40 &&
        kept.assignments[0].home.x == 200 && kept.assignments[1].home.x == 300,
        "a snapped pile replaced the saved homes");
    const auto buried = iconpages::Arrange(piled, stacked, {{11, 1}}, screen, {}, {});
    passed &= check(!buried.changed && buried.moves.size() == 2 &&
        buried.assignments[0].home.x == 200 && buried.assignments[1].home.x == 300 &&
        buried.moves[0].at.x == -4000,
        "a snapped pile was saved as the home");
    std::vector<iconpages::Assignment> cells{
        {L"C:\\Desktop\\one.lnk", 11, 0, {11, 2}},
        {L"C:\\Desktop\\two.lnk", 11, 0, {11, 2}},
        {L"C:\\Desktop\\three.lnk", 11, 0, {11, 105}},
        {L"C:\\Desktop\\other.lnk", 11, 1, {11, 2}},
    };
    const std::vector<iconpages::Monitor> spread{{11, {0, 0, 400, 300}, 0}};
    passed &= check(iconpages::Separate(cells, {}, spread, 100, 100) &&
        cells[0].home.x == 11 && cells[0].home.y == 2 &&
        cells[1].home.x == 100 && cells[1].home.y == 0 &&
        cells[2].home.x == 11 && cells[2].home.y == 105 &&
        cells[3].home.x == 11 && cells[3].home.y == 2,
        "piled homes were not given their own cells");
    // A desktop refresh brings the parked icons back onto the screen. Alignment turned
    // back on counts the same: it drags them there.
    const RECT lattice{0, 0, 800, 600};
    const POINT origin{10, 20};
    const POINT onCell = iconpages::SnapToGrid({110, 210}, lattice, 100, 100, origin);
    const POINT edge = iconpages::SnapToGrid({790, 590}, lattice, 100, 100, origin);
    passed &= check(onCell.x == 110 && onCell.y == 220 && edge.x == 710 && edge.y == 520 &&
        iconpages::SnapToGrid({0, 0}, lattice, 100, 100, origin).x == 10,
        "a point between cells was not snapped onto the grid");
    passed &= check(!iconpages::Moved({34, 33, false, false}, 33) &&
        iconpages::Moved({34, 30, false, false}, 33) && iconpages::Moved({34, 33, true, false}, 33) &&
        iconpages::Moved({34, 33, false, true}, 33), "parked icons that came back were not noticed");
    if (!passed) return 1;
    return 0;
}
