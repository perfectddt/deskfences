#pragma once

#include "layout.h"

#include <functional>
#include <string_view>

namespace snapshots {
std::optional<std::filesystem::path> FileForName(const std::filesystem::path& layoutFile,
                                                std::wstring_view name);
bool SaveRecovery(const std::filesystem::path& layoutFile, const layout::State& state);
std::optional<layout::State> OpenManager(HINSTANCE instance, HWND owner,
                                        const std::filesystem::path& layoutFile,
                                        const std::function<std::optional<layout::State>()>& capture);
struct Automation {
    bool daily = false;
    bool onChange = false;
};
Automation LoadAutomation(const std::filesystem::path& layoutFile);
bool SaveAutomation(const std::filesystem::path& layoutFile, const Automation& automation);
bool SaveAutomatic(const std::filesystem::path& layoutFile, const layout::State& state, std::wstring_view name);
}
