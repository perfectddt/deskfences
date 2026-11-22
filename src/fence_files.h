#pragma once
#include <windows.h>
#include <oleidl.h>
#include <filesystem>
#include <functional>
#include <vector>
#include <utility>

namespace files {
using Paths = std::vector<std::filesystem::path>;
struct MoveResult {
    Paths arrived;
    std::vector<std::pair<std::filesystem::path,std::filesystem::path>> relocated;
    bool complete = false;
};
MoveResult Move(HWND owner, const Paths& sources, const std::filesystem::path& destination);
enum class DropMode { Desktop, Reference, Folder };
inline constexpr DWORD altModifier = 0x20; // OLE grfKeyState MK_ALT
DropMode ModeForKeys(DWORD keys);
using Drop = std::function<bool(const Paths&, DropMode)>;
using Notice = std::function<void(bool active, DropMode)>;
IDropTarget* DropTarget(HWND owner, Drop receive, Notice notice = {});
}
