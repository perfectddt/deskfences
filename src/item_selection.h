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
    // Asks whether a drag of item `index` to (x,y), in list-client pixels, stays inside its fence.
    // A true answer takes the drag over. (-1,x,y) then reports where the pointer is, and false
    // from it means the pointer left the fence and the item is dragged out instead. (-3,x,y)
    // puts the item down at (x,y), and -2 gives the move up.
    std::function<bool(int,int,int)> moveItem;
};
bool Install(HWND list, Geometry geometry);
bool Active(HWND list);
std::vector<int> Indices(HWND list);
void Choose(HWND list, int index, WPARAM modifiers);
}
