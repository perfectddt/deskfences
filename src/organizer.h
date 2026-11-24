#pragma once
#include "rule_store.h"
#include "desktop_catalog.h"
#include "drop_mode.h"
#include <windows.h>
#include <functional>
namespace organizer {
struct Plan {
    std::wstring name;
    std::filesystem::path file;
    std::filesystem::path destination;
    std::vector<desktop::RuleText> conditions;
    std::vector<desktop::Rule> compiled;
    bool all = true;
    files::DropMode mode = files::DropMode::Folder;
    bool automatic = false;
    bool included = true;
    bool Matches(const desktop::Item& item) const;
};
std::vector<Plan> Load(const std::filesystem::path& layoutFile);
bool Enabled(const std::filesystem::path& layoutFile);
bool SetEnabled(const std::filesystem::path& layoutFile, bool enabled);
struct Destination { std::wstring name; std::filesystem::path folder; };
void Open(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile,
    const std::vector<Destination>& destinations, const std::function<void()>& changed,
    const std::function<unsigned(const desktop::Catalog&)>& run);
}
