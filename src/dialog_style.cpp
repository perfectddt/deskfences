#include "dialog_style.h"
#include "text_match.h"
#include "ui_theme.h"
#include "appearance_ids.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <array>
#include <string>
#include <string_view>
#include <vector>
#include <cstring>
#include <uxtheme.h>
#include <algorithm>
#include <climits>

namespace ui {
namespace {
const themes::Palette& palette=themes::Colors();

void Fill(HDC dc, const RECT& rect, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void Box(HDC dc, RECT rect, COLORREF color, COLORREF outline, int radius) {
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, color);
    SetDCPenColor(dc, outline);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
}

void Frame(HDC dc, RECT rect, COLORREF color, int radius) {
    if (rect.right <= rect.left + 1 || rect.bottom <= rect.top + 1) return;
    const auto region = CreateRoundRectRgn(rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    if (!region) return;
    SetDCBrushColor(dc, color);
    FrameRgn(dc, region, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)), 1, 1);
    DeleteObject(region);
}

int Scaled(HWND window, int value) {
    const auto dpi = GetDpiForWindow(window);
    return MulDiv(value, dpi ? static_cast<int>(dpi) : 96, 96);
}

enum class Control { Button, Combo, Slider, Frame, Edit, Swatch };
constexpr UINT_PTR childStyle = 1;
constexpr int desktopPageDivider = 717;
constexpr wchar_t pageKey[] = L"DeskFences.SettingsPage";

int TextHeight(HWND window) {
    const auto dc=GetDC(window);
    const int saved=SaveDC(dc);
    SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0)));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc,&metrics);
    RestoreDC(dc,saved);
    ReleaseDC(window,dc);
    return metrics.tmHeight;
}

constexpr wchar_t pageMarkProp[] = L"DeskFences.PageMark";
constexpr wchar_t markedProp[] = L"DeskFences.Marked";
constexpr wchar_t pageTopProp[] = L"DeskFences.PageTop";
constexpr UINT_PTR markId = 7;

std::wstring_view PageQuery(HWND control) {
    const auto page = GetParent(control);
    if (!page) return {};
    const auto* stored = static_cast<const std::wstring*>(GetPropW(page, pageMarkProp));
    return stored ? std::wstring_view(*stored) : std::wstring_view{};
}

// The matched characters sit on the accent colour so a search can be seen after the page changes.
void DrawMarkedText(HDC dc, std::wstring_view text, RECT rect, UINT format, std::wstring_view query, COLORREF color) {
    SetTextColor(dc, color);
    if (query.empty() || !text::ContainsFolded(text, query)) {
        DrawTextW(dc, text.data(), static_cast<int>(text.size()), &rect, format);
        return;
    }
    RECT measured{0, 0, 0, 0};
    DrawTextW(dc, text.data(), static_cast<int>(text.size()), &measured, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
    const int textWidth = measured.right;
    const int textHeight = std::max(1L, measured.bottom);
    const int boxWidth = std::max(0L, rect.right - rect.left);
    const int boxHeight = std::max(0L, rect.bottom - rect.top);
    if (textWidth <= 0 || boxWidth <= 0 || boxHeight <= 0) {
        DrawTextW(dc, text.data(), static_cast<int>(text.size()), &rect, format);
        return;
    }
    int x = rect.left;
    if (format & DT_CENTER) x += std::max(0, (boxWidth - textWidth) / 2);
    else if (format & DT_RIGHT) x += std::max(0, boxWidth - textWidth);
    int y = rect.top;
    if (format & DT_VCENTER) y += std::max(0, (boxHeight - textHeight) / 2);
    else if (format & DT_BOTTOM) y += std::max(0, boxHeight - textHeight);
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    std::size_t index = 0;
    while (index < text.size()) {
        std::size_t at = text.size();
        for (std::size_t probe = index; probe + query.size() <= text.size(); ++probe) {
            if (text::EqualFolded(text.substr(probe, query.size()), query)) { at = probe; break; }
        }
        const auto drawRun = [&](std::wstring_view run, bool mark) {
            if (run.empty()) return;
            SIZE size{};
            GetTextExtentPoint32W(dc, run.data(), static_cast<int>(run.size()), &size);
            if (mark) {
                RECT pill{x - 1, y, x + size.cx + 2, y + textHeight};
                Box(dc, pill, palette.accent, palette.accent, textHeight);
            }
            RECT runRect{x, y, x + std::max<LONG>(size.cx, 1) + 2, y + textHeight};
            SetTextColor(dc, mark ? themes::AccentText() : color);
            DrawTextW(dc, run.data(), static_cast<int>(run.size()), &runRect,
                DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
            x += size.cx;
        };
        if (at > index) drawRun(text.substr(index, at - index), false);
        if (at >= text.size()) break;
        drawRun(text.substr(at, query.size()), true);
        index = at + query.size();
    }
    RestoreDC(dc, saved);
}

COLORREF Surface(HWND window) {
    if (GetDlgCtrlID(window) == 607) return palette.sidebar;
    const auto parent = GetParent(window);
    RECT control{};
    GetWindowRect(window,&control);
    const POINT center{(control.left+control.right)/2,(control.top+control.bottom)/2};
    for (HWND child = GetWindow(parent,GW_CHILD); child; child = GetWindow(child,GW_HWNDNEXT)) {
        if (child == window) continue;
        wchar_t type[16]{};
        GetClassNameW(child,type,16);
        if (lstrcmpW(type,L"Button") != 0 || (GetWindowLongPtrW(child,GWL_STYLE) & BS_TYPEMASK) != BS_GROUPBOX) continue;
        RECT group{};
        GetWindowRect(child,&group);
        if (PtInRect(&group,center)) return palette.card;
    }
    return GetPropW(parent,pageKey) ? palette.card : palette.canvas;
}

void PaintControl(HWND window, HDC dc, Control control) {
    RECT rect{};
    GetClientRect(window, &rect);
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    const auto kind = style & BS_TYPEMASK;
    const auto focus = GetFocus() == window;
    const auto enabled = IsWindowEnabled(window);
    const auto query = PageQuery(window);
    const COLORREF ink = enabled ? palette.ink : palette.muted;
    const int padding = Scaled(window, 8);
    const int rounding = Scaled(window, 9);
    const int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    if (const auto font = SendMessageW(window, WM_GETFONT, 0, 0)) SelectObject(dc, reinterpret_cast<HFONT>(font));
    SetTextColor(dc, enabled ? palette.ink : palette.muted);
    Fill(dc, rect, Surface(window));
    std::wstring label;
    if (control == Control::Combo) {
        const auto selected = SendMessageW(window, CB_GETCURSEL, 0, 0);
        if (selected >= 0) {
            const auto length = SendMessageW(window, CB_GETLBTEXTLEN, selected, 0);
            if (length >= 0) {
                label.resize(static_cast<std::size_t>(length) + 1);
                SendMessageW(window, CB_GETLBTEXT, selected, reinterpret_cast<LPARAM>(label.data()));
                label.resize(length);
            }
        }
        RECT face = rect;
        Box(dc, face, palette.field, focus ? palette.accent : palette.edge, rounding);
        const int x = face.right - padding - 4;
        const int y = (face.top + face.bottom) / 2;
        const POINT arrow[]{{x - 4, y - 2}, {x, y + 2}, {x + 4, y - 2}};
        SetDCPenColor(dc, palette.muted);
        Polyline(dc, arrow, 3);
        face.left += padding;
        face.right -= padding * 3;
        DrawMarkedText(dc, label, face, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS, query, ink);
    } else if (control == Control::Slider) {
        RECT track{}, thumb{};
        SendMessageW(window, TBM_GETCHANNELRECT, 0, reinterpret_cast<LPARAM>(&track));
        SendMessageW(window, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&thumb));
        const int y = (track.top + track.bottom) / 2;
        const LONG center = (thumb.left + thumb.right) / 2;
        Fill(dc, {track.left, y - 2, track.right, y + 2}, palette.edge);
        Fill(dc, {track.left, y - 2, center, y + 2}, palette.accent);
        const int dot = Scaled(window, 6);
        Box(dc, {center - dot, y - dot, center + dot + 1, y + dot + 1}, palette.accent, focus ? palette.ink : palette.accent, dot * 2);
    } else {
        std::array<wchar_t, 256> text{};
        GetWindowTextW(window, text.data(), static_cast<int>(text.size()));
        if (kind == BS_GROUPBOX) {
            // Keep the stroke inside the control. A frame drawn on the window edge
            // is clipped, which is why the right and bottom sides disappear.
            const int inset = std::max(1, Scaled(window, 1));
            InflateRect(&rect, -inset, -inset);
            if (rect.right <= rect.left || rect.bottom <= rect.top) {
                RestoreDC(dc, saved);
                return;
            }
            const int titleBand = text[0] ? Scaled(window, 8) : 0;
            RECT body = rect;
            body.top += titleBand;
            Fill(dc, body, palette.card);
            Frame(dc, body, palette.edge, rounding);
            if (text[0]) {
                SIZE size{};
                GetTextExtentPoint32W(dc, text.data(), lstrlenW(text.data()), &size);
                RECT heading{padding, 0, padding * 2 + size.cx, size.cy};
                if (heading.right > rect.right - padding) heading.right = rect.right - padding;
                Fill(dc, heading, palette.card);
                heading.left += padding / 2;
                DrawMarkedText(dc, std::wstring_view(text.data()), heading,
                    DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS, query, palette.muted);
            }
        } else if (kind == BS_AUTOCHECKBOX || kind == BS_CHECKBOX || kind == BS_AUTORADIOBUTTON || kind == BS_RADIOBUTTON) {
            const bool checked = SendMessageW(window, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (rect.right - rect.left >= Scaled(window,160) && rect.bottom >= Scaled(window,24)) {
                Box(dc,rect,palette.card,palette.card,rounding);
                const int width = Scaled(window,38), height = Scaled(window,20);
                const int left = rect.right-padding-width;
                const int top = (rect.bottom-height)/2;
                Box(dc,{left,top,left+width,top+height},checked ? palette.accent : palette.field,checked ? palette.accent : palette.edge,height);
                const int dot = height-Scaled(window,6);
                const int x = checked ? left+width-dot-Scaled(window,3) : left+Scaled(window,3);
                Box(dc,{x,top+Scaled(window,3),x+dot,top+Scaled(window,3)+dot},checked ? themes::AccentText() : palette.ink,
                    checked ? themes::AccentText() : palette.ink,dot);
                rect.left += padding*2;
                rect.right = left-padding;
                DrawMarkedText(dc, std::wstring_view(text.data()), rect,
                    DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS, query, ink);
                if (focus) { rect.left -= padding; DrawFocusRect(dc,&rect); }
                RestoreDC(dc,saved);
                return;
            }
            const int side = Scaled(window, 14);
            const int y = (rect.bottom - side) / 2;
            const bool radio = kind == BS_AUTORADIOBUTTON || kind == BS_RADIOBUTTON;
            Box(dc, {1, y, side + 1, y + side}, checked ? palette.accent : palette.field, focus ? palette.ink : palette.edge, radio ? side : 4);
            if (checked) {
                SetDCPenColor(dc, themes::AccentText());
                const POINT tick[]{{side / 4, y + side / 2}, {side / 2, y + 3 * side / 4}, {4 * side / 5, y + side / 4}};
                Polyline(dc, tick, 3);
            }
            rect.left += side + padding;
            DrawMarkedText(dc, std::wstring_view(text.data()), rect, DT_SINGLELINE | DT_VCENTER, query, ink);
        } else {
            const auto state = SendMessageW(window, BM_GETSTATE, 0, 0);
            const bool primary = enabled && kind == BS_DEFPUSHBUTTON;
            const auto fill = primary ? palette.accent : (enabled && (state & BST_PUSHED) ? palette.edge : palette.field);
            Box(dc, rect, fill, focus ? palette.accent : palette.edge, rounding);
            DrawMarkedText(dc, std::wstring_view(text.data()), rect,
                DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS, query,
                primary ? themes::AccentText() : ink);
        }
    }
    RestoreDC(dc, saved);
}

LRESULT Colors(UINT message, WPARAM dc, HWND control = nullptr) {
    const bool input = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX;
    const auto brush = control && GetDlgCtrlID(control) == 601 ? palette.sidebar : input ? palette.field : control ? Surface(control) : palette.canvas;
    const auto context = reinterpret_cast<HDC>(dc);
    SetTextColor(context, palette.ink);
    SetBkColor(context, brush);
    if (!input) SetBkMode(context, TRANSPARENT);
    SetDCBrushColor(context, brush);
    return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
}

LRESULT CALLBACK Child(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data) {
    const auto control = static_cast<Control>(data);
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, Child, id);
    if (message == WM_CTLCOLORLISTBOX) return Colors(message, wParam);
    if (control == Control::Edit && message == WM_NCCALCSIZE) {
        const auto result=DefSubclassProc(window,message,wParam,lParam);
        auto& rect=wParam ? reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0] : *reinterpret_cast<RECT*>(lParam);
        const int height=std::max(0L,rect.bottom-rect.top);
        const int textHeight=std::min(height,TextHeight(window));
        rect.top+=(height-textHeight)/2;
        rect.bottom=rect.top+textHeight;
        const int horizontal=std::min<LONG>(Scaled(window,8),std::max(0L,(rect.right-rect.left-1)/2));
        rect.left+=horizontal;
        rect.right-=horizontal;
        return result;
    }
    if (control == Control::Edit && message == WM_SETFONT) {
        const auto result=DefSubclassProc(window,message,wParam,lParam);
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        return result;
    }
    if (control == Control::Frame || control == Control::Edit) {
        if (GetDlgCtrlID(window) == 602 && (message == WM_PAINT || message == WM_PRINTCLIENT)) {
            const auto result = DefSubclassProc(window,message,wParam,lParam);
            if (!GetWindowTextLengthW(window)) {
                const auto dc = message == WM_PRINTCLIENT ? reinterpret_cast<HDC>(wParam) : GetDC(window);
                const int saved = SaveDC(dc);
                RECT rect{};
                GetClientRect(window,&rect);
                rect.left += control == Control::Edit ? 0 : Scaled(window,8);
                SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0)));
                SetTextColor(dc,palette.muted);
                SetBkMode(dc,TRANSPARENT);
                DrawTextW(dc,L"搜索设置",-1,&rect,DT_SINGLELINE | DT_VCENTER);
                RestoreDC(dc,saved);
                if (message == WM_PAINT) ReleaseDC(window,dc);
            }
            return result;
        }
        if (message == WM_NCPAINT) {
            if (control == Control::Frame) DefSubclassProc(window, message, wParam, lParam);
            if (const auto dc = GetWindowDC(window)) {
                const int saved=SaveDC(dc);
                RECT rect{};
                GetWindowRect(window, &rect);
                RECT client{};
                GetClientRect(window,&client);
                MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&client),2);
                OffsetRect(&client,-rect.left,-rect.top);
                OffsetRect(&rect, -rect.left, -rect.top);
                if (control == Control::Edit) {
                    ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom);
                    Fill(dc,rect,Surface(window));
                    Box(dc,rect,palette.field,GetFocus() == window ? palette.accent : palette.edge,Scaled(window,8));
                } else {
                    SetDCBrushColor(dc, GetFocus() == window ? palette.accent : palette.edge);
                    FrameRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                }
                RestoreDC(dc,saved);
                ReleaseDC(window, dc);
            }
            return 0;
        }
        if (message == WM_SETFOCUS || message == WM_KILLFOCUS)
            RedrawWindow(window, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    if (control == Control::Swatch) {
        // The map paints every pixel itself. Erasing first flashes the dialog color while dragging.
        if (message == WM_ERASEBKGND) return TRUE;
        // Keep the static's own paint so the color map still arrives as WM_DRAWITEM.
        // Clicks stay on this control, so also hand them to the dialog that samples them.
        if (message == WM_LBUTTONDOWN || message == WM_MOUSEMOVE || message == WM_LBUTTONUP) {
            const HWND owner = GetParent(window);
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            MapWindowPoints(window, owner, &point, 1);
            SendMessageW(owner, message, wParam, MAKELPARAM(point.x, point.y));
        }
        return DefSubclassProc(window, message, wParam, lParam);
    }
    if (message == WM_ERASEBKGND) return TRUE;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(window, &paint);
        PaintControl(window, dc, control);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_PRINTCLIENT) {
        PaintControl(window, reinterpret_cast<HDC>(wParam), control);
        return 0;
    }
    const auto result = DefSubclassProc(window, message, wParam, lParam);
    switch (message) {
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_SETTEXT:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_KEYDOWN: case WM_KEYUP:
    case BM_SETCHECK: case BM_SETSTATE: case BM_SETSTYLE:
    case CB_SETCURSEL: case TBM_SETPOS:
        InvalidateRect(window, nullptr, FALSE);
        break;
    }
    return result;
}

BOOL CALLBACK StyleChild(HWND window, LPARAM) {
    std::array<wchar_t, 32> name{};
    GetClassNameW(window, name.data(), static_cast<int>(name.size()));
    const std::wstring_view type(name.data());
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (type == L"Edit" || type == L"ListBox")
        SetWindowTheme(window,themes::Dark() ? L"DarkMode_Explorer" : L"Explorer",nullptr);
    // A themed drop-down ignores CB_SETITEMHEIGHT, so the closed field stays shorter
    // than the button beside it. This combo is painted here and does not need the theme.
    if (type == L"ComboBox") SetWindowTheme(window, L"", L"");
    if (type == L"Edit" || type == L"ListBox") {
        SetWindowLongPtrW(window,GWL_STYLE,style & ~WS_BORDER);
        SetWindowLongPtrW(window,GWL_EXSTYLE,GetWindowLongPtrW(window,GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        if (type == L"ListBox" && GetDlgCtrlID(window) != 601 && GetDlgCtrlID(window) != 221)
            SendMessageW(window,LB_SETITEMHEIGHT,0,Scaled(window,30));
    }
    if (type == L"ListBox" && GetDlgCtrlID(window) == 601) {
        SetWindowLongPtrW(window,GWL_STYLE,style & ~WS_BORDER);
        SetWindowLongPtrW(window,GWL_EXSTYLE,GetWindowLongPtrW(window,GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
        return TRUE;
    }
    if (type == L"Button") {
        if ((style & BS_TYPEMASK) == BS_GROUPBOX) {
            SetWindowLongPtrW(window, GWL_STYLE, style | WS_CLIPSIBLINGS);
            SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        SetWindowSubclass(window, Child, childStyle, static_cast<DWORD_PTR>(Control::Button));
    }
    else if (type == L"Static" && (style & SS_TYPEMASK) == SS_OWNERDRAW && (style & SS_NOTIFY)) {
        // Owner-drawn color maps must deliver clicks to the dialog, not swallow them.
        SetWindowSubclass(window, Child, childStyle, static_cast<DWORD_PTR>(Control::Swatch));
    }
    else if (type == L"ComboBox" && (style & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
        SetWindowSubclass(window, Child, childStyle, static_cast<DWORD_PTR>(Control::Combo));
    else if (type == TRACKBAR_CLASSW) SetWindowSubclass(window, Child, childStyle, static_cast<DWORD_PTR>(Control::Slider));
    else if (type == L"Edit" && !(style & ES_MULTILINE)) {
        SetWindowSubclass(window,Child,childStyle,static_cast<DWORD_PTR>(Control::Edit));
        SendMessageW(window,EM_SETMARGINS,EC_LEFTMARGIN | EC_RIGHTMARGIN,0);
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    else if (type == L"Edit" || type == L"ListBox")
        SetWindowSubclass(window, Child, childStyle, static_cast<DWORD_PTR>(Control::Frame));
    return TRUE;
}

LRESULT CALLBACK Dialog(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, Dialog, id);
    switch (message) {
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item && item->CtlType == ODT_STATIC && (item->CtlID == desktopPageDivider || item->CtlID == IDC_ITEM_APPEARANCE_DIVIDER)) {
            const int x = item->rcItem.left;
            Fill(item->hDC, {x, item->rcItem.top, x + 1, item->rcItem.bottom}, palette.edge);
            return TRUE;
        }
        if (!item || item->CtlType != ODT_LISTBOX || item->CtlID == 601 || item->CtlID == 221) break;
        Fill(item->hDC,item->rcItem,palette.field);
        if (item->itemID == static_cast<UINT>(-1)) return TRUE;
        const auto length = SendMessageW(item->hwndItem,LB_GETTEXTLEN,item->itemID,0);
        if (length < 0 || length > 32768) return TRUE;
        std::wstring text(static_cast<std::size_t>(length)+1,L'\0');
        SendMessageW(item->hwndItem,LB_GETTEXT,item->itemID,reinterpret_cast<LPARAM>(text.data()));
        RECT rect = item->rcItem;
        const int saved = SaveDC(item->hDC);
        if (item->itemState & ODS_SELECTED) {
            Box(item->hDC,rect,palette.selection,palette.selection,Scaled(window,6));
            Fill(item->hDC,{rect.left,rect.top+Scaled(window,5),rect.left+Scaled(window,3),rect.bottom-Scaled(window,5)},palette.accent);
        }
        SelectObject(item->hDC,reinterpret_cast<HFONT>(SendMessageW(item->hwndItem,WM_GETFONT,0,0)));
        SetBkMode(item->hDC,TRANSPARENT);
        SetTextColor(item->hDC,palette.ink);
        rect.left += Scaled(window,10);
        rect.right -= Scaled(window,8);
        const auto flags = GetWindowLongPtrW(item->hwndItem,GWL_STYLE) & WS_HSCROLL ? 0 : DT_END_ELLIPSIS;
        DrawMarkedText(item->hDC, std::wstring_view(text.c_str()), rect,
            DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | flags, PageQuery(item->hwndItem), palette.ink);
        RestoreDC(item->hDC,saved);
        return TRUE;
    }
    case WM_ERASEBKGND: {
        RECT rect{};
        GetClientRect(window, &rect);
        const auto dc=reinterpret_cast<HDC>(wParam);
        const int saved=SaveDC(dc);
        Fill(dc,rect,palette.canvas);
        if (GetPropW(window,pageKey)) Box(dc,rect,palette.card,palette.edge,Scaled(window,12));
        RestoreDC(dc,saved);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC: {
        std::array<wchar_t, 16> name{};
        GetClassNameW(reinterpret_cast<HWND>(lParam), name.data(), static_cast<int>(name.size()));
        return Colors(std::wstring_view(name.data()) == L"Edit" ? WM_CTLCOLOREDIT : message, wParam,reinterpret_cast<HWND>(lParam));
    }
    case WM_CTLCOLORDLG: case WM_CTLCOLORBTN: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX:
        return Colors(message, wParam,reinterpret_cast<HWND>(lParam));
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

struct DialogEntry {
    DLGPROC procedure;
    LPARAM data;
    HWND host = nullptr;
    RECT area{};
    HFONT font = nullptr;
    UINT resource = 0;
    RECT board{};
    std::vector<std::pair<HWND, RECT>> framedControls{};
    ~DialogEntry() { if (font) DeleteObject(font); }
};
thread_local HWND pageHost = nullptr;
thread_local RECT pageArea{};
thread_local std::vector<HWND> activeDialogs;
thread_local bool closingDialogs = false;
constexpr wchar_t procedureKey[] = L"DeskFences.DialogProcedure";

bool PrepareFramedPage(HWND window, DialogEntry& entry) {
    const bool fence = entry.resource == IDD_FENCE_APPEARANCE;
    if (!fence && entry.resource != IDD_ITEM_APPEARANCE && entry.resource != 880) return false;
    const int frame = fence ? IDC_FENCE_PROPERTIES_FRAME : entry.resource == 880 ? 895 : IDC_ITEM_APPEARANCE_FRAME;
    const auto first = GetDlgItem(window, frame);
    const auto last = fence ? GetDlgItem(window, IDC_TITLE_OUTLINE_FRAME) : first;
    RECT left{}, right{};
    if (!GetWindowRect(first, &left) || !GetWindowRect(last, &right)) return false;
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&left), 2);
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&right), 2);
    entry.board.left = left.left;
    entry.board.right = right.right;
    entry.board.top = left.top;
    int bottom = 0;
    for (auto control = GetWindow(window, GW_CHILD); control; control = GetWindow(control, GW_HWNDNEXT)) {
        if (!(GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE)) continue;
        RECT bounds{};
        GetWindowRect(control, &bounds);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&bounds), 2);
        entry.board.top = std::min(entry.board.top, bounds.top);
        bottom = std::max(bottom, static_cast<int>(bounds.bottom));
        entry.framedControls.emplace_back(control, bounds);
    }
    const int pad = Scaled(window, 16);
    SetPropW(window, L"DeskFences.PageMinWidth", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(entry.board.right - entry.board.left + 2 * pad)));
    SetPropW(window, L"DeskFences.PageHeight", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(bottom - entry.board.top + 2 * pad)));
    return true;
}

void LayoutFramedPage(HWND page, const DialogEntry& entry, int width) {
    const int pad = Scaled(page, 16);
    const int baseWidth = entry.board.right - entry.board.left;
    const auto position = [&](int x) { return pad + MulDiv(x - entry.board.left, width - 2 * pad, baseWidth); };
    // Keep the shared card margins and scale the authored grid as a unit so each
    // frame retains the same inset around its own controls when the window widens.
    for (const auto& [control, bounds] : entry.framedControls) {
        if (const int id = GetDlgCtrlID(control); id == IDOK || id == IDCANCEL) continue;
        if (!IsWindow(control)) continue;
        const int left = position(bounds.left);
        const int right = position(bounds.right);
        // For drop-downs, the window height in SetWindowPos also changes the popup.
        int height = bounds.bottom - bounds.top;
        wchar_t type[16]{};
        GetClassNameW(control, type, 16);
        if (lstrcmpW(type, L"ComboBox") == 0) {
            RECT dropped{};
            if (SendMessageW(control, CB_GETDROPPEDCONTROLRECT, 0, reinterpret_cast<LPARAM>(&dropped)))
                height = dropped.bottom - dropped.top;
        }
        const int controlWidth = GetDlgCtrlID(control) == IDC_ITEM_APPEARANCE_DIVIDER ? 1 : right - left;
        SetWindowPos(control, nullptr, left, pad + bounds.top - entry.board.top, controlWidth, height,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    }
}

void PreparePage(HWND window) {
    int left=INT_MAX,top=INT_MAX;
    for (auto child=GetWindow(window,GW_CHILD); child; child=GetWindow(child,GW_HWNDNEXT)) {
        wchar_t type[16]{};
        GetClassNameW(child,type,16);
        if (lstrcmpW(type,L"Button") == 0 && (GetWindowLongPtrW(child,GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX) continue;
        RECT rect{};
        GetWindowRect(child,&rect);
        MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&rect),2);
        left=std::min<int>(left,rect.left);
        top=std::min<int>(top,rect.top);
    }
    const int dx=left == INT_MAX ? 0 : Scaled(window,16)-left;
    const int dy=top == INT_MAX ? 0 : Scaled(window,16)-top;
    RECT page{};
    GetClientRect(window,&page);
    int height=0, buttonTop=INT_MAX, buttonBottom=0;
    for (auto child=GetWindow(window,GW_CHILD); child; child=GetWindow(child,GW_HWNDNEXT)) {
        RECT rect{};
        GetWindowRect(child,&rect);
        MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&rect),2);
        SetWindowPos(child,nullptr,rect.left+dx,rect.top+dy,0,0,SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        rect.top += dy;
        rect.bottom += dy;
        wchar_t type[16]{};
        GetClassNameW(child,type,16);
        if (lstrcmpW(type,L"Button") == 0 && (GetWindowLongPtrW(child,GWL_STYLE) & BS_TYPEMASK) == BS_PUSHBUTTON) {
            buttonTop=std::min<int>(buttonTop,rect.top);
            buttonBottom=std::max<int>(buttonBottom,rect.bottom);
        }
        height=std::max(height,static_cast<int>(rect.bottom)+Scaled(window,16));
    }
    if (buttonBottom && buttonBottom-buttonTop <= Scaled(window,4)) height=buttonBottom+Scaled(window,16);
    SetPropW(window,L"DeskFences.PageMinWidth",reinterpret_cast<HANDLE>(static_cast<INT_PTR>(page.right+dx)));
    SetPropW(window,L"DeskFences.PageHeight",reinterpret_cast<HANDLE>(static_cast<INT_PTR>(height)));
}

struct BoardItem {
    HWND window = nullptr;
    RECT rect{};
    bool group = false;
    bool footer = false;
    bool check = false;
};

// Board first, then one shared left/right. Wide fields grow to that edge;
// short buttons slide to it so they stay equal to their designed width.
void SnapBoardGrid(HWND page, int width) {
    const int pad = Scaled(page, 16);
    const int boardLeft = pad;
    const int boardRight = width - pad;
    if (boardRight - boardLeft < Scaled(page, 160)) return;

    std::vector<BoardItem> items;
    int minLeft = INT_MAX;
    int maxRight = 0;
    for (auto child = GetWindow(page, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        BoardItem item;
        item.window = child;
        GetWindowRect(child, &item.rect);
        MapWindowPoints(nullptr, page, reinterpret_cast<POINT*>(&item.rect), 2);
        wchar_t type[32]{};
        GetClassNameW(child, type, 32);
        const auto style = GetWindowLongPtrW(child, GWL_STYLE);
        const int kind = style & BS_TYPEMASK;
        const int id = GetDlgCtrlID(child);
        item.group = lstrcmpW(type, L"Button") == 0 && kind == BS_GROUPBOX;
        item.footer = id == IDOK || id == IDCANCEL;
        item.check = lstrcmpW(type, L"Button") == 0 &&
            (kind == BS_AUTOCHECKBOX || kind == BS_CHECKBOX || kind == BS_AUTORADIOBUTTON || kind == BS_RADIOBUTTON);
        // Group frames stay put. Stretching them to the board edge puts the border
        // on top of labels and clips the right and bottom strokes against the card.
        if (!item.group && !item.footer) {
            minLeft = std::min<int>(minLeft, item.rect.left);
            maxRight = std::max<int>(maxRight, item.rect.right);
        }
        items.push_back(item);
    }
    if (minLeft == INT_MAX || maxRight <= minLeft) return;

    const int shift = boardLeft - minLeft;
    const int slack = boardRight - (maxRight + shift);
    const int slop = Scaled(page, 8);
    const int wide = Scaled(page, 96);
    HDWP pack = BeginDeferWindowPos(static_cast<int>(items.size()));
    for (const auto& item : items) {
        if (item.group) continue;
        int left = item.rect.left + shift;
        int right = item.rect.right + shift;
        const int oldWidth = right - left;
        const bool atLeft = item.rect.left <= minLeft + slop;
        const bool atRight = item.rect.right >= maxRight - slop;
        if (!item.footer && atLeft) left = boardLeft;
        if (!item.footer && atRight && slack != 0) {
            if (item.check || oldWidth >= wide)
                right += slack;
            else
                left += slack;
        }
        const int designedWidth = item.rect.right - item.rect.left;
        const int designedHeight = item.rect.bottom - item.rect.top;
        const bool hairline = designedWidth <= Scaled(page, 4) || designedHeight <= Scaled(page, 2);
        if (!hairline && right < left + Scaled(page, 12)) right = left + Scaled(page, 12);
        if (left == item.rect.left && right - left == item.rect.right - item.rect.left) continue;
        const int height = item.rect.bottom - item.rect.top;
        pack = DeferWindowPos(pack, item.window, nullptr, left, item.rect.top, right - left, height,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        if (!pack) {
            SetWindowPos(item.window, nullptr, left, item.rect.top, right - left, height,
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
            pack = BeginDeferWindowPos(16);
        }
    }
    if (pack) EndDeferWindowPos(pack);
    // A full-width frame follows the same right edge as the buttons. The stroke is
    // painted one pixel in, so the window itself sits just past that edge.
    const int stroke = std::max(1, Scaled(page, 1));
    for (const auto& item : items) {
        if (!item.group) continue;
        int left = item.rect.left + shift;
        int right = item.rect.right + shift;
        if (item.rect.right >= maxRight - slop) right = boardRight + stroke;
        if (left == item.rect.left && right == item.rect.right) continue;
        SetWindowPos(item.window, nullptr, left, item.rect.top, right - left,
            item.rect.bottom - item.rect.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    }
    if (const auto divider = GetDlgItem(page, desktopPageDivider)) {
        RECT rect{};
        GetWindowRect(divider, &rect);
        MapWindowPoints(nullptr, page, reinterpret_cast<POINT*>(&rect), 2);
        SetWindowPos(divider, nullptr, rect.left, rect.top, 1, rect.bottom - rect.top,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    }
}

void AlignDesktopPageActions(HWND page) {
    const auto leftButton = GetDlgItem(page, 710);
    const auto rightButton = GetDlgItem(page, 711);
    if (!leftButton || !rightButton || !GetDlgItem(page, desktopPageDivider)) return;
    RECT left{}, right{};
    GetWindowRect(leftButton, &left);
    GetWindowRect(rightButton, &right);
    MapWindowPoints(nullptr, page, reinterpret_cast<POINT*>(&left), 2);
    MapWindowPoints(nullptr, page, reinterpret_cast<POINT*>(&right), 2);
    const int gap = Scaled(page, 12);
    const int width = (right.right - left.left - gap) / 2;
    if (width <= 0) return;
    constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
    SetWindowPos(leftButton, nullptr, left.left, left.top, width, left.bottom - left.top, flags);
    SetWindowPos(rightButton, nullptr, right.right - width, right.top, width, right.bottom - right.top, flags);
    // Dialog units can round a label's right edge differently from a button's.
    for (const int id : {720, 712}) {
        const auto label = GetDlgItem(page, id);
        RECT bounds{};
        if (!GetWindowRect(label, &bounds)) continue;
        MapWindowPoints(nullptr, page, reinterpret_cast<POINT*>(&bounds), 2);
        SetWindowPos(label, nullptr, 0, 0, right.right - bounds.left, bounds.bottom - bounds.top,
            flags | SWP_NOMOVE);
    }
}

void AlignControlBands(HWND page) {
    struct Band { HWND window; RECT rect; wchar_t type[32]; bool button = false; };
    std::vector<Band> bands;
    for (auto child = GetWindow(page, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        // An embedded page is still hidden during its first layout. Only skip controls
        // that are themselves hidden.
        const auto style = GetWindowLongPtrW(child, GWL_STYLE);
        if (!(style & WS_VISIBLE)) continue;
        Band band;
        band.window = child;
        GetClassNameW(child, band.type, 32);
        const int kind = style & BS_TYPEMASK;
        band.button = lstrcmpW(band.type, L"Button") == 0 && kind != BS_GROUPBOX &&
            kind != BS_AUTOCHECKBOX && kind != BS_CHECKBOX && kind != BS_AUTORADIOBUTTON && kind != BS_RADIOBUTTON;
        const int id = GetDlgCtrlID(child);
        const bool heightLabel = lstrcmpW(band.type, L"Static") == 0 && (style & SS_CENTERIMAGE) &&
            (id == 896 || id == 897 || id == 923);
        band.button = band.button || heightLabel;
        if (!band.button && lstrcmpW(band.type, L"ComboBox") != 0 && lstrcmpW(band.type, L"Edit") != 0) continue;
        GetWindowRect(child, &band.rect);
        MapWindowPoints(nullptr, page, reinterpret_cast<POINT*>(&band.rect), 2);
        bands.push_back(band);
    }
    const int tolerance = Scaled(page, 8);
    for (std::size_t index = 0; index < bands.size(); ++index) {
        const bool indexIsCombo = lstrcmpW(bands[index].type, L"ComboBox") == 0;
        int top = indexIsCombo ? INT_MAX : bands[index].rect.top;
        int bottom = indexIsCombo ? 0 : bands[index].rect.bottom;
        std::vector<std::size_t> row{index};
        for (std::size_t other = index + 1; other < bands.size(); ++other) {
            if (std::abs(bands[other].rect.top - bands[index].rect.top) > tolerance) continue;
            row.push_back(other);
            if (lstrcmpW(bands[other].type, L"ComboBox") == 0) continue;
            top = std::min(top, static_cast<int>(bands[other].rect.top));
            bottom = std::max(bottom, static_cast<int>(bands[other].rect.bottom));
        }
        if (row.size() < 2 || bottom <= top) continue;
        const int height = bottom - top;
        for (const auto member : row) {
            auto& band = bands[member];
            if (lstrcmpW(band.type, L"ComboBox") == 0) continue;
            if (band.rect.top == top && band.rect.bottom == bottom) continue;
            SetWindowPos(band.window, nullptr, band.rect.left, top, band.rect.right - band.rect.left, height,
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
            band.rect.top = top;
            band.rect.bottom = bottom;
        }
    }
    // The closed combo ignores the window height (that size is the drop-down list).
    // Match the selection field itself to the button, and keep the list tall enough to open.
    for (auto& band : bands) {
        if (lstrcmpW(band.type, L"ComboBox") != 0) continue;
        const Band* button = nullptr;
        for (const auto& other : bands) {
            if (!other.button) continue;
            if (std::abs(other.rect.top - band.rect.top) > tolerance) continue;
            if (!button || other.rect.bottom - other.rect.top > button->rect.bottom - button->rect.top)
                button = &other;
        }
        if (!button) continue;
        const int closed = button->rect.bottom - button->rect.top;
        const int listRow = std::max(1, static_cast<int>(SendMessageW(band.window, CB_GETITEMHEIGHT, 0, 0)));
        RECT drop{};
        SendMessageW(band.window, CB_GETDROPPEDCONTROLRECT, 0, reinterpret_cast<LPARAM>(&drop));
        const int dropped = std::max(static_cast<int>(drop.bottom - drop.top), closed + listRow * 8);
        SetWindowPos(band.window, nullptr, band.rect.left, button->rect.top,
            band.rect.right - band.rect.left, dropped, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);

        // Windows adds its own padding to the selection item. Compare the actual
        // closed window with the button so the outer edges match exactly.
        int itemHeight = static_cast<int>(SendMessageW(band.window, CB_GETITEMHEIGHT, static_cast<WPARAM>(-1), 0));
        for (int attempt = 0; attempt < 3 && itemHeight > 0; ++attempt) {
            RECT actual{};
            if (!GetWindowRect(band.window, &actual)) break;
            const int difference = closed - (actual.bottom - actual.top);
            if (!difference) break;
            const int next = itemHeight + difference;
            if (next < 1 || SendMessageW(band.window, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), next) == CB_ERR) break;
            itemHeight = next;
        }
    }
}

std::wstring ControlText(HWND window) {
    const int length = GetWindowTextLengthW(window);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(window, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

bool TextStatic(HWND window) {
    const auto kind = GetWindowLongPtrW(window, GWL_STYLE) & SS_TYPEMASK;
    return kind == SS_LEFT || kind == SS_CENTER || kind == SS_RIGHT || kind == SS_SIMPLE ||
        kind == SS_LEFTNOWORDWRAP;
}

std::wstring ComboFace(HWND combo) {
    const auto selected = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (selected < 0) return ControlText(combo);
    const auto length = SendMessageW(combo, CB_GETLBTEXTLEN, selected, 0);
    if (length <= 0 || length > 512) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    SendMessageW(combo, CB_GETLBTEXT, selected, reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<std::size_t>(length));
    return text;
}

bool ListHas(HWND list, std::wstring_view query, bool scroll) {
    const auto count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    for (LRESULT index = 0; index < count; ++index) {
        const auto length = SendMessageW(list, LB_GETTEXTLEN, index, 0);
        if (length <= 0 || length > 1024) continue;
        std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
        SendMessageW(list, LB_GETTEXT, index, reinterpret_cast<LPARAM>(text.data()));
        if (!text::ContainsFolded(std::wstring_view(text.c_str()), query)) continue;
        if (scroll) SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(index), 0);
        return true;
    }
    return false;
}

LRESULT CALLBACK MarkedLabel(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_NCDESTROY) {
        RemovePropW(window, markedProp);
        RemoveWindowSubclass(window, MarkedLabel, id);
    }
    if (message != WM_PAINT && message != WM_PRINTCLIENT && message != WM_ERASEBKGND)
        return DefSubclassProc(window, message, wParam, lParam);
    if (message == WM_ERASEBKGND) return TRUE;
    PAINTSTRUCT paint{};
    const auto dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wParam);
    RECT rect{};
    GetClientRect(window, &rect);
    Fill(dc, rect, Surface(window));
    const int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    if (const auto font = SendMessageW(window, WM_GETFONT, 0, 0))
        SelectObject(dc, reinterpret_cast<HFONT>(font));
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    UINT format = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
    const auto kind = style & SS_TYPEMASK;
    if (kind == SS_CENTER) format |= DT_CENTER;
    else if (kind == SS_RIGHT) format |= DT_RIGHT;
    DrawMarkedText(dc, ControlText(window), rect, format, PageQuery(window),
        IsWindowEnabled(window) ? palette.ink : palette.muted);
    RestoreDC(dc, saved);
    if (message == WM_PAINT) EndPaint(window, &paint);
    return 0;
}

HWND FirstSearchHit(HWND page, std::wstring_view query) {
    if (query.empty()) return nullptr;
    HWND compact = nullptr;
    HWND any = nullptr;
    int compactTop = INT_MAX;
    int anyTop = INT_MAX;
    const int compactLimit = Scaled(page, 48);
    for (HWND child = GetWindow(page, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsWindowVisible(child)) continue;
        wchar_t type[24]{};
        GetClassNameW(child, type, 24);
        if (lstrcmpW(type, L"Edit") == 0) continue;
        bool hit = false;
        if (lstrcmpW(type, L"ComboBox") == 0) hit = text::ContainsFolded(ComboFace(child), query);
        else if (lstrcmpW(type, L"ListBox") == 0) hit = ListHas(child, query, false);
        else hit = text::ContainsFolded(ControlText(child), query);
        if (!hit) continue;
        RECT rect{};
        GetWindowRect(child, &rect);
        const int height = static_cast<int>(rect.bottom - rect.top);
        if (rect.top < anyTop) { any = child; anyTop = rect.top; }
        if (height > 0 && height <= compactLimit && rect.top < compactTop) {
            compact = child;
            compactTop = rect.top;
        }
    }
    return compact ? compact : any;
}

void RevealSearchMark(HWND page) {
    const auto host = GetParent(page);
    if (!host || !GetPropW(page, pageKey)) return;
    const int laid = static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(page, pageTopProp)));
    if (!laid) return;
    RECT place{};
    GetWindowRect(page, &place);
    MapWindowPoints(nullptr, host, reinterpret_cast<POINT*>(&place), 2);
    int y = laid;
    if (const auto* stored = static_cast<const std::wstring*>(GetPropW(page, pageMarkProp))) {
        if (const auto control = FirstSearchHit(page, *stored)) {
            RECT controlRect{};
            GetWindowRect(control, &controlRect);
            MapWindowPoints(nullptr, host, reinterpret_cast<POINT*>(&controlRect), 2);
            const int offset = static_cast<int>(controlRect.top - place.top);
            const int height = std::max(1, static_cast<int>(controlRect.bottom - controlRect.top));
            RECT client{};
            GetClientRect(host, &client);
            const int visibleBottom = client.bottom - Scaled(host, 12);
            const int viewHeight = visibleBottom - laid;
            if (viewHeight > 0 && height >= viewHeight) y = laid - offset;
            else if (laid + offset + height > visibleBottom) y = visibleBottom - height - offset;
            if (y > laid) y = laid;
        }
    }
    if (y == place.top) return;
    SetWindowPos(page, nullptr, place.left, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void ApplySearchMarks(HWND page, std::wstring_view query) {
    const auto trimmed = std::wstring(text::Trim(query));
    auto* current = static_cast<std::wstring*>(GetPropW(page, pageMarkProp));
    if (trimmed.empty()) {
        if (current) {
            RemovePropW(page, pageMarkProp);
            delete current;
        }
    } else if (current) *current = trimmed;
    else SetPropW(page, pageMarkProp, new std::wstring(trimmed));
    for (HWND child = GetWindow(page, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t type[24]{};
        GetClassNameW(child, type, 24);
        const bool label = lstrcmpW(type, L"Static") == 0 && TextStatic(child);
        const bool edit = lstrcmpW(type, L"Edit") == 0;
        bool hit = false;
        if (!trimmed.empty() && !edit && IsWindowVisible(child)) {
            if (lstrcmpW(type, L"ComboBox") == 0) hit = text::ContainsFolded(ComboFace(child), trimmed);
            else if (lstrcmpW(type, L"ListBox") == 0) hit = ListHas(child, trimmed, true);
            else hit = text::ContainsFolded(ControlText(child), trimmed);
        }
        if (label) {
            const bool marked = GetPropW(child, markedProp) != nullptr;
            if (hit && !marked) {
                SetWindowSubclass(child, MarkedLabel, markId, 0);
                SetPropW(child, markedProp, reinterpret_cast<HANDLE>(1));
            } else if (!hit && marked) {
                RemovePropW(child, markedProp);
                RemoveWindowSubclass(child, MarkedLabel, markId);
            }
        }
        InvalidateRect(child, nullptr, TRUE);
    }
    RevealSearchMark(page);
    InvalidateRect(page, nullptr, FALSE);
}

INT_PTR CALLBACK StartDialog(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto& entry = *reinterpret_cast<DialogEntry*>(lParam);
        if (entry.host) SetPropW(window,pageKey,reinterpret_cast<HANDLE>(1));
        if (!SetPropW(window, procedureKey, &entry)) {
            EndDialog(window, IDCANCEL);
            return FALSE;
        }
        activeDialogs.push_back(window);
        entry.font = CreateFontW(-Scaled(window,14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        if (entry.font) {
            SendMessageW(window,WM_SETFONT,reinterpret_cast<WPARAM>(entry.font),FALSE);
            for (HWND child = GetWindow(window,GW_CHILD); child; child = GetWindow(child,GW_HWNDNEXT))
                SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(entry.font),FALSE);
        }
        HIGHCONTRASTW contrast{};
        contrast.cbSize = sizeof(contrast);
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        if (!(contrast.dwFlags & HCF_HIGHCONTRASTON)) {
            const BOOL dark = themes::Dark();
            SetWindowLongPtrW(window, GWL_STYLE, GetWindowLongPtrW(window, GWL_STYLE) | WS_CLIPCHILDREN);
            DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &palette.canvas, sizeof(palette.canvas));
            DwmSetWindowAttribute(window, DWMWA_TEXT_COLOR, &palette.ink, sizeof(palette.ink));
            DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &palette.edge, sizeof(palette.edge));
            SetWindowSubclass(window, Dialog, 1, 0);
            // Group boxes move behind other controls, so capture the current order first.
            std::vector<HWND> controls;
            for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
                controls.push_back(child);
            for (const HWND child : controls) StyleChild(child, 0);
        }
        if (entry.host) {
            if (!PrepareFramedPage(window, entry)) PreparePage(window);
            EnableWindow(entry.host, TRUE);
            SetPropW(entry.host, L"DeskFences.SettingsChild", window);
            RECT rect{};
            GetWindowRect(window, &rect);
            // 版面相对右侧内容区四边等距：左右同距、上下同距，跨页共用同一边距。
            const int margin = Scaled(entry.host,24);
            const int neededWidth = entry.area.left + static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(window,L"DeskFences.PageMinWidth"))) + margin;
            const int neededHeight = entry.area.top + static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(window,L"DeskFences.PageHeight"))) + margin;
            RECT client{}, outer{};
            GetClientRect(entry.host, &client);
            GetWindowRect(entry.host, &outer);
            SetWindowPos(entry.host, nullptr, 0, 0,
                std::max(neededWidth, static_cast<int>(client.right)) + outer.right - outer.left - client.right,
                std::max(neededHeight, static_cast<int>(client.bottom)) + outer.bottom - outer.top - client.bottom,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            LayoutPage(entry.host,entry.area.left,entry.area.top);
        }
        if (!entry.host && entry.resource == 900) AlignControlBands(window);
        const auto result = entry.procedure(window, message, wParam, entry.data);
        if (entry.host && IsWindow(window)) {
            if (const auto* mark = static_cast<const std::wstring*>(GetPropW(entry.host, L"DeskFences.SearchMark")))
                if (!mark->empty() || GetPropW(window, pageMarkProp)) ApplySearchMarks(window, *mark);
            ShowWindow(window,SW_SHOWNA);
            RedrawWindow(entry.host,nullptr,nullptr,RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        }
        return result;
    }
    const auto* entry = reinterpret_cast<const DialogEntry*>(GetPropW(window, procedureKey));
    if (!entry) return FALSE;
    if (entry->host && message == WM_COMMAND && LOWORD(wParam) == IDCANCEL) {
        PostMessageW(entry->host, WM_CLOSE, 0, 0);
        return TRUE;
    }
    if (message == WM_NCDESTROY) {
        if (auto* query = static_cast<std::wstring*>(RemovePropW(window, pageMarkProp))) delete query;
        std::erase(activeDialogs, window);
        RemovePropW(window, procedureKey);
    }
    return entry->procedure(window, message, wParam, lParam);
}
}

void MarkSearch(HWND page, std::wstring_view query) {
    if (page) ApplySearchMarks(page, query);
}

void LayoutPage(HWND host,int left,int top) {
    const auto child=static_cast<HWND>(GetPropW(host,L"DeskFences.SettingsChild"));
    if (!child) return;
    RECT client{};
    GetClientRect(host,&client);
    const int minimum=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(child,L"DeskFences.PageMinWidth")));
    const int height=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(child,L"DeskFences.PageHeight")));
    // left/top 已是内容区原点（侧栏右侧 + 标题下方）。版面再留出相同右边距/底边距。
    const int margin=Scaled(host,24);
    const int width=std::max(minimum,static_cast<int>(client.right)-left-margin);
    // 版面外框贴标题下沿，多余高度留在下面，不垂直居中。
    SetWindowPos(child,nullptr,left,top,width,height,SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    SetPropW(child, pageTopProp, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(top)));
    const auto* entry = static_cast<const DialogEntry*>(GetPropW(child, procedureKey));
    const bool framed = entry && !entry->framedControls.empty();
    if (framed) LayoutFramedPage(child, *entry, width);
    else {
        SnapBoardGrid(child, width);
        AlignDesktopPageActions(child);
    }
    AlignControlBands(child);
    int contentRight=0;
    for (auto control = framed ? nullptr : GetWindow(child, GW_CHILD); control; control=GetWindow(control,GW_HWNDNEXT)) {
        const int id=GetDlgCtrlID(control);
        if (id == IDOK || id == IDCANCEL) continue;
        wchar_t type[16]{};
        GetClassNameW(control,type,16);
        if (lstrcmpW(type,L"Button") == 0 && (GetWindowLongPtrW(control,GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX) continue;
        RECT rect{};
        GetWindowRect(control,&rect);
        MapWindowPoints(nullptr,child,reinterpret_cast<POINT*>(&rect),2);
        contentRight=std::max(contentRight,static_cast<int>(rect.right));
    }
    const int padding=Scaled(host,16);
    int right=contentRight > 0 ? contentRight : width-padding;
    for (const auto id : {IDCANCEL,IDOK}) {
        const auto button=GetDlgItem(child,id);
        if (!button) continue;
        RECT rect{};
        GetWindowRect(button,&rect);
        const int buttonWidth=rect.right-rect.left,buttonHeight=rect.bottom-rect.top;
        SetWindowPos(button,nullptr,right-buttonWidth,height-padding-buttonHeight,0,0,
            SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        right-=buttonWidth+Scaled(host,10);
    }
    RevealSearchMark(child);
}

void RefreshTheme(HWND) {
    EnumThreadWindows(GetCurrentThreadId(),[](HWND dialog,LPARAM) -> BOOL {
        if (!GetPropW(dialog,procedureKey)) return TRUE;
        const BOOL dark=themes::Dark();
        DwmSetWindowAttribute(dialog,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
        DwmSetWindowAttribute(dialog,DWMWA_CAPTION_COLOR,&palette.canvas,sizeof(palette.canvas));
        DwmSetWindowAttribute(dialog,DWMWA_TEXT_COLOR,&palette.ink,sizeof(palette.ink));
        DwmSetWindowAttribute(dialog,DWMWA_BORDER_COLOR,&palette.edge,sizeof(palette.edge));
        std::vector<HWND> controls;
        EnumChildWindows(dialog,[](HWND child,LPARAM data) -> BOOL {
            reinterpret_cast<std::vector<HWND>*>(data)->push_back(child);
            return TRUE;
        },reinterpret_cast<LPARAM>(&controls));
        for (const auto child : controls) StyleChild(child,0);
        RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
        return TRUE;
    },0);
}

bool DialogsClosing() {
    return closingDialogs;
}

void CloseDialogsForExit() {
    closingDialogs = true;
    const auto dialogs = activeDialogs;
    for (auto it = dialogs.rbegin(); it != dialogs.rend(); ++it) {
        if (GetPropW(*it, procedureKey)) EndDialog(*it, IDCANCEL);
    }
}

bool ShellClass(HWND window) {
    wchar_t name[32]{};
    if (!window || !GetClassNameW(window, name, 32)) return false;
    return !lstrcmpW(name, L"Progman") || !lstrcmpW(name, L"WorkerW") ||
        !lstrcmpW(name, L"SHELLDLL_DefView");
}

HWND DialogOwner(HWND owner) {
    if (!owner) return nullptr;
    // DialogBox disables its owner for the whole modal loop. A fence is a child of
    // the desktop, so the top-level owner is Progman. Disabling that drops every
    // click on the desktop, and the disable can stay after the dialog is gone.
    if (GetWindowLongPtrW(owner, GWL_STYLE) & WS_CHILD)
        owner = GetAncestor(owner, GA_ROOT);
    return ShellClass(owner) ? nullptr : owner;
}

void ReleaseStuckShell() {
    const HWND shell = GetShellWindow();
    if (!shell || IsWindowEnabled(shell) || GetWindow(shell, GW_ENABLEDPOPUP)) return;
    EnableWindow(shell, TRUE);
}

INT_PTR ShowDialogTemplate(HINSTANCE instance, const DLGTEMPLATE* resource, HWND owner, DLGPROC procedure, LPARAM data) {
    if (closingDialogs) return IDCANCEL;
    if (!pageHost) owner = DialogOwner(owner);
    DialogEntry entry{procedure, data};
    const auto result = DialogBoxIndirectParamW(instance, resource, owner, StartDialog, reinterpret_cast<LPARAM>(&entry));
    ReleaseStuckShell();
    return result;
}

INT_PTR ShowDialog(HINSTANCE instance, LPCWSTR resource, HWND owner, DLGPROC procedure, LPARAM data) {
    if (closingDialogs) return IDCANCEL;
    if (!pageHost) owner = DialogOwner(owner);
    DialogEntry entry{procedure, data};
    if (IS_INTRESOURCE(resource)) entry.resource = static_cast<UINT>(reinterpret_cast<UINT_PTR>(resource));
    if (pageHost) {
        entry.host = pageHost;
        entry.area = pageArea;
        pageHost = nullptr;
        const auto source = FindResourceW(instance, resource, RT_DIALOG);
        const auto loaded = source ? LoadResource(instance, source) : nullptr;
        const auto bytes = loaded ? LockResource(loaded) : nullptr;
        const DWORD length = source ? SizeofResource(instance, source) : 0;
        if (!bytes || length < 26) return -1;
        std::vector<WORD> buffer((length + 1) / 2);
        std::memcpy(buffer.data(), bytes, length);
        const bool extended = buffer[1] == 0xffff;
        const std::size_t offset = extended ? 12 : 0;
        DWORD style{};
        std::memcpy(&style, reinterpret_cast<BYTE*>(buffer.data()) + offset, sizeof(style));
        style &= ~(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | WS_BORDER);
        style |= WS_CHILD | DS_CONTROL | WS_CLIPCHILDREN;
        std::memcpy(reinterpret_cast<BYTE*>(buffer.data()) + offset, &style, sizeof(style));
        const DWORD exStyle = WS_EX_CONTROLPARENT;
        std::memcpy(reinterpret_cast<BYTE*>(buffer.data()) + (extended ? 8 : 4), &exStyle, sizeof(exStyle));
        const auto result = DialogBoxIndirectParamW(instance, reinterpret_cast<DLGTEMPLATE*>(buffer.data()), entry.host,
            StartDialog, reinterpret_cast<LPARAM>(&entry));
        RemovePropW(entry.host, L"DeskFences.SettingsChild");
        ReleaseStuckShell();
        return result;
    }
    const auto result = DialogBoxParamW(instance, resource, owner, StartDialog, reinterpret_cast<LPARAM>(&entry));
    ReleaseStuckShell();
    return result;
}

void EmbedPage(HWND host, const RECT& area, const std::function<void()>& open) {
    const auto previous = pageHost;
    const auto previousArea = pageArea;
    pageHost = host;
    pageArea = area;
    open();
    pageHost = previous;
    pageArea = previousArea;
}
}

