#pragma once

#include "org_tasks.h"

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
    std::wstring text;
    std::wstring file;
    std::filesystem::path path;
};

struct Settings {
    bool enabled = false;
    std::filesystem::path orgFolder;
    std::wstring filter = L"status:TODO deadline:today";
};

std::wstring SerializeLocal(const std::vector<Item>& items);
std::vector<Item> ParseLocal(std::wstring_view stored);
bool Visible(const Item& item, View view);
int Count(const std::vector<Item>& items, View view);
std::vector<Item> FromOrg(const orgtasks::ReadResult& result);

std::optional<Settings> ParseSettings(std::wstring_view stored);
std::wstring SerializeSettings(const Settings& settings);

}
