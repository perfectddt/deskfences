#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace orgtasks {
struct Item {
    std::wstring title;
    std::wstring status;
    wchar_t priority = 0;
    bool done = false;
    bool today = false;
    std::wstring file;
    std::filesystem::path path;
    std::vector<std::wstring> tags;
};

struct ReadResult {
    std::vector<Item> items;
    bool missing = false;
    bool limited = false;
};

// Reads TODO, NEXT, DONE, CNCL headlines and "- [ ]" checkboxes from .org files.
// filter accepts words (all required), -word, status:, priority:, tag:, file:, and deadline:today.
ReadResult ReadFolder(const std::filesystem::path& folder, std::wstring_view filter);
}
