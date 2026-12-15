#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <map>
#include <cstdint>

namespace pages {
struct Options {
    bool enabled = true;
    bool keyboard = true;
    bool wheel = true;
    bool chordDrag = true;
    bool reveal = true;
    std::map<std::uint64_t,unsigned> counts;
    std::map<std::uint64_t,unsigned> active;
    bool fencesHidden = false;
    bool desktopMode = true;
    bool pinned = false;
    bool snap = true;
    bool showIndex = true;
    // Real desktop icons sit on the system grid. Off leaves a free arrangement alone.
    bool iconAlign = false;
    // 0–8 are the corners and edges. 9 is the dragged position, stored as thousandths of the work area.
    unsigned indexAnchor = 1;
    unsigned indexX = 500;
    unsigned indexY = 80;
};
RECT PlaceIndicator(const RECT& work, SIZE size, unsigned anchor, unsigned xPermille, unsigned yPermille);
void ShowIndicator(HINSTANCE instance, HMONITOR monitor, unsigned page, unsigned total,
    Options& options, const std::filesystem::path& layoutFile, std::wstring text = {},
    HWND anchorList = nullptr);
Options Load(const std::filesystem::path& layoutFile);
bool Save(const std::filesystem::path& layoutFile, const Options& options);
struct Display { HMONITOR monitor; std::wstring name; std::uint64_t identity = 0; };
struct Editor {
    Options& options;
    const std::filesystem::path& layoutFile;
    std::vector<Display> displays;
    std::size_t selected = 0;
    std::function<unsigned(HMONITOR)> current;
    std::function<void(HMONITOR, unsigned)> select;
    std::function<void(HMONITOR, unsigned)> move;
    std::function<void(HMONITOR, unsigned)> create;
    std::function<void()> changed;
    std::wstring status;
    std::function<unsigned(HMONITOR)> count;
    std::function<bool(HMONITOR,unsigned)> resize;
    std::function<void()> dissolve;
    HWND dialog = nullptr;
    std::function<std::wstring(HMONITOR, unsigned)> moveIcons{};
};
void Open(HINSTANCE instance, HWND owner, Editor& editor);
void SyncCurrentPage(Editor& editor, HMONITOR monitor);
}
