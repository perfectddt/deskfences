#pragma once

#include <windows.h>
#include <oleidl.h>

#include <filesystem>
#include <memory>

namespace portal {
IDropTarget* CreateDropTarget(HWND owner, std::shared_ptr<const std::filesystem::path> folder);
}
