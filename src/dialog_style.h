#pragma once
#include <windows.h>
#include <functional>

namespace ui {
bool DialogsClosing();
void CloseDialogsForExit();
INT_PTR ShowDialogTemplate(HINSTANCE instance, const DLGTEMPLATE* resource, HWND owner, DLGPROC procedure, LPARAM data);
INT_PTR ShowDialog(HINSTANCE instance, LPCWSTR resource, HWND owner, DLGPROC procedure, LPARAM data);
void EmbedPage(HWND host, const RECT& area, const std::function<void()>& open);
void RefreshTheme(HWND host);
void LayoutPage(HWND host, int left, int top);
}
