#pragma once
#include <windows.h>
#include <functional>
#include <string_view>

namespace ui {
bool DialogsClosing();
void CloseDialogsForExit();
// A modal dialog must never disable Progman. If one already did, and no popup is
// still up, turn the desktop back on so its fence children receive clicks again.
void ReleaseStuckShell();
INT_PTR ShowDialogTemplate(HINSTANCE instance, const DLGTEMPLATE* resource, HWND owner, DLGPROC procedure, LPARAM data);
INT_PTR ShowDialog(HINSTANCE instance, LPCWSTR resource, HWND owner, DLGPROC procedure, LPARAM data);
void EmbedPage(HWND host, const RECT& area, const std::function<void()>& open);
void RefreshTheme(HWND host);
void LayoutPage(HWND host, int left, int top);
// Paint `query` inside labels on `page` with a highlight, and bring the first one into view.
// An empty query clears the highlight. The text of the controls is not changed.
void MarkSearch(HWND page, std::wstring_view query);
}
