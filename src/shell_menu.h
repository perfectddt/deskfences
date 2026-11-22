#pragma once
#include <windows.h>
#include <string>
#include <vector>
namespace shellmenu {
bool Show(HWND owner, std::wstring& path, POINT point);
bool Show(HWND owner, std::vector<std::wstring>& paths, POINT point);
}
