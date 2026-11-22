#pragma once
#include <windows.h>
#include <map>
#include <memory>
#include <string>

namespace menus {
bool Contains(HMENU root, HMENU menu);
void PaintPopupBorder(HDC dc, SIZE size, UINT dpi);
class Theme {
public:
    Theme() = default;
    ~Theme();
    Theme(const Theme&) = delete;
    Theme& operator=(const Theme&) = delete;
    void Refresh(HWND owner, HMENU menu);
    bool Measure(MEASUREITEMSTRUCT& item) const;
    bool Draw(const DRAWITEMSTRUCT& item) const;
    void Round(HWND popup) const;
    void RoundVisible(HWND owner) const;
    bool charcoal = false;
    bool light = false;
private:
    struct Row { std::wstring label; bool separator=false; bool submenu=false; };
    const Row* Find(ULONG_PTR pointer) const;
    int Scale(int value) const;
    std::map<std::pair<HMENU,int>,std::unique_ptr<Row>> rows;
    HFONT font=nullptr;
    HFONT icons=nullptr;
    HBRUSH background=nullptr;
    UINT dpi=96;
    COLORREF fill=RGB(13,43,105);
};
}
