#pragma once
#include <windows.h>
#include <functional>
namespace settings {
struct Context { std::function<void(int, HWND)> open; bool rulesAvailable = true; };
int Open(HINSTANCE instance, HWND owner, Context context);
}
