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
    // Free-form note shown below the title. For Org items this is only a cached
    // copy; the live value comes from orgtasks::ReadBody at edit time.
    std::wstring body;
};

struct Settings {
    bool enabled = false;
    std::filesystem::path orgFolder;
    std::wstring filter;
    // Folder for images pasted into a body. Empty keeps the Org default of placing
    // images next to the .org file that owns the entry.
    std::filesystem::path imageFolder;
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

std::optional<Settings> ParseSettings(std::wstring_view stored);
std::wstring SerializeSettings(const Settings& settings);
// An empty filter reads every Org task. A missing color keeps the built-in palette.
COLORREF MarkerColor(const Settings& settings, const Item& item);
const wchar_t* MarkerName(int index);

}
