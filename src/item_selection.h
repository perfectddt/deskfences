#pragma once
#include <windows.h>
#include <functional>
#include <vector>

namespace selection {
struct Geometry {
    std::function<RECT(int)> item;
    std::function<RECT()> viewport;
    std::function<int()> offset;
    std::function<void(int)> scroll;
    std::function<void()> dragItems;
};
bool Install(HWND list, Geometry geometry);
bool Active(HWND list);
std::vector<int> Indices(HWND list);
void Choose(HWND list, int index, WPARAM modifiers);
}
