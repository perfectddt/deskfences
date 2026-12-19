#pragma once

#include "org_tasks.h"

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace todo {

inline constexpr wchar_t kDefaultFileFont[] = L"黑体";
inline COLORREF DefaultFileColor() { return RGB(158, 162, 170); }

enum class View { All, Today, Important, Done };

struct Item {
    wchar_t mark = L' ';
    bool today = false;
    int color = 0;
    std::wstring text;
    std::wstring file;
    std::filesystem::path path;
    std::uint64_t anchor = 0;
    std::wstring status;
    bool checkbox = false;
    wchar_t priority = 0;
    std::vector<std::wstring> tags;
    std::wstring scheduled;
    std::wstring deadline;
    std::wstring closed;
    // The headline level and the headlines above the entry, the nearest first. Kept from
    // the last read so the filter box can narrow by them without reading the files again.
    int level = 1;
    std::vector<std::wstring> ancestors;
    // An Org headline with no TODO keyword. It is a row only when the setting asks for one.
    bool plain = false;
    // Free-form note shown below the title. For Org items this is only a cached
    // copy; the live value comes from orgtasks::ReadBody at edit time.
    std::wstring body;
};

struct Settings {
    bool enabled = false;
    std::filesystem::path orgFolder;
    std::wstring filter;
    // When set, a headline with no TODO keyword is a row. Tasks under it hang from that
    // row. Off, the headline stays hidden and a task hangs from the nearest task above it.
    bool plainHeadlines = false;
    // Folder for images pasted into a body. Empty keeps the Org default of placing
    // images next to the .org file that owns the entry.
    std::filesystem::path imageFolder;
    // Command opened from the visual editor. {file}, {line} and {col} are replaced.
    // Empty means the editor has no external program yet.
    std::wstring externalCommand;
    // Unset colors follow the fence. The font is a face name; empty keeps the fence font.
    bool hasButtonFill = false;
    bool hasButtonText = false;
    COLORREF buttonFill = 0;
    COLORREF buttonText = 0;
    std::wstring buttonFont;
    // The row title, the words before the file name. An empty font keeps the fence font.
    std::wstring titleFont;
    bool titleBold = false;
    bool hasTitleColor = false;
    COLORREF titleColor = 0;
    // The file name drawn after the title. Empty follows the fence; otherwise the default
    // is kDefaultFileFont, not bold, in DefaultFileColor().
    std::wstring fileFont = kDefaultFileFont;
    bool fileBold = false;
    bool hasFileColor = false;
    COLORREF fileColor = 0;
    // Where a new or moved entry starts. An empty file means inbox.org. An empty parent
    // means the top level. placeUsesLast reuses the file and parent chosen last time.
    bool placeUsesLast = false;
    std::wstring defaultFile;
    std::wstring defaultParent;
    std::wstring lastFile;
    std::wstring lastParent;
    COLORREF colors[8]{
        RGB(232, 84, 84), RGB(232, 152, 48), RGB(232, 196, 64), RGB(72, 176, 96),
        RGB(48, 160, 216), RGB(92, 116, 232), RGB(156, 108, 220), RGB(220, 108, 156)};
};

std::wstring SerializeLocal(const std::vector<Item>& items);
std::vector<Item> ParseLocal(std::wstring_view stored);
bool Visible(const Item& item, View view);
int Count(const std::vector<Item>& items, View view);
std::vector<Item> FromOrg(const orgtasks::ReadResult& result);
orgtasks::Item ToOrg(const Item& item);

// One row of a folded list. `parent` indexes this same vector, or -1 when the row is a root.
// A row branches when another row in the list sits under it.
struct TreePlace {
    int parent = -1;
    int depth = 0;
    bool branch = false;
};

// The rows of `order`, in that order. A row hangs under the nearest earlier row of the same
// file that is still a headline above it. Headlines that are not tasks do not count, so a
// task under a different heading stays a root instead of borrowing an earlier task.
std::vector<TreePlace> PlaceTree(const std::vector<Item>& items, const std::vector<std::size_t>& order);
// Stable enough to remember which rows the user opened. The line anchor keeps two copies apart.
std::wstring TreeKey(const Item& item);

std::optional<Settings> ParseSettings(std::wstring_view stored);
std::wstring SerializeSettings(const Settings& settings);
// Empty, or a relative .org path with no "." or ".." parts.
bool ValidPlaceFile(std::wstring_view name);
// "2\t父标题". Empty means the top level.
std::wstring PlaceParentKey(int level, std::wstring_view title);
bool ParsePlaceParent(std::wstring_view key, int& level, std::wstring& title);
// "H2 · 父标题", ignoring the indent used in the parent list.
bool ParentFromLabel(std::wstring_view label, int& level, std::wstring& title);
struct PlacePreference { std::wstring file; std::wstring parent; };
PlacePreference ActivePlace(const Settings& settings);
// Fills {file}, {line} and {col}. A command with none of them gets "path:line" appended.
std::wstring ExpandExternalCommand(std::wstring_view command, const std::filesystem::path& file, unsigned line);

// One [[file:path]] or [[file:path][label]] whose path is a picture.
// `begin`/`end` cover the whole link, including the brackets and a label.
struct ImageLink {
    std::wstring link;
    std::size_t begin = 0;
    std::size_t end = 0;
};
std::vector<ImageLink> ImageLinks(std::wstring_view text);
// Drops one picture link. A line that contains nothing else goes with it.
// An index past the end leaves the text unchanged.
std::wstring WithoutImageLink(std::wstring text, std::size_t index);
// An empty filter reads every Org task. A missing color keeps the built-in palette.
COLORREF MarkerColor(const Settings& settings, const Item& item);
const wchar_t* MarkerName(int index);

}
