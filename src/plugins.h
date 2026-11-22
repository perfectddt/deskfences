#pragma once

#include "fence_search.h"

#include <windows.h>
#include <filesystem>

namespace plugins {
void OpenManager(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile, SearchSource source);
}
