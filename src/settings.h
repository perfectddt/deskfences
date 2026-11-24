#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
namespace settings {
struct Context {
    std::function<void(int, HWND)> open;
    std::function<bool()> flush;
    bool rulesAvailable = true;
    std::filesystem::path layoutFile;
};
int Open(HINSTANCE instance, HWND owner, Context context);
}
