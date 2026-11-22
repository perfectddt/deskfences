#pragma once

#include "layout.h"

#include <functional>

namespace snapshots {
std::optional<std::filesystem::path> FileForName(const std::filesystem::path& layoutFile,
                                                std::wstring_view name);
bool SaveRecovery(const std::filesystem::path& layoutFile, const layout::State& state);
std::optional<layout::State> OpenManager(HINSTANCE instance, HWND owner,
                                        const std::filesystem::path& layoutFile,
                                        const std::function<std::optional<layout::State>()>& capture);
}
