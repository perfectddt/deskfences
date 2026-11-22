#include "menu_style.h"
#include <dwmapi.h>
#include <commctrl.h>
#include <algorithm>

namespace menus {
bool Contains(HMENU root,HMENU menu) {
    if (!root) return false;
    if (root == menu) return true;
    for (int index=0; index<GetMenuItemCount(root); ++index)
        if (Contains(GetSubMenu(root,index),menu)) return true;
    return false;
}
namespace {
constexpr wchar_t frameProperty[] = L"DeskFences.MenuFrame";
constexpr wchar_t toneProperty[] = L"DeskFences.MenuCharcoal";
constexpr UINT_PTR frameSubclass = 85;
constexpr COLORREF menuBackground = RGB(13,43,105);
constexpr COLORREF menuBorder = RGB(70,96,155);
constexpr COLORREF charcoalBackground = RGB(32,36,44);
constexpr COLORREF charcoalBorder = RGB(58,64,76);
constexpr COLORREF lightBackground = RGB(249,249,251);
constexpr COLORREF lightBorder = RGB(210,214,222);
constexpr wchar_t lightProperty[] = L"DeskFences.MenuLight";
struct PopupFrame {
    SIZE size{};
    UINT dpi=96;
};
HRGN PopupRegion(SIZE size,UINT dpi) {
    const int diameter=std::max(2,MulDiv(12,dpi,96));
    return CreateRoundRectRgn(0,0,size.cx,size.cy,diameter,diameter);
}
void ResizeFrame(HWND popup,PopupFrame& frame) {
    RECT bounds{};
    if (!GetWindowRect(popup,&bounds)) return;
    const SIZE size{bounds.right-bounds.left,bounds.bottom-bounds.top};
    const UINT dpi=GetDpiForWindow(popup);
    if (size.cx == frame.size.cx && size.cy == frame.size.cy && dpi == frame.dpi) return;
    frame.size=size;
    frame.dpi=dpi;
    const auto region=PopupRegion(size,dpi);
    if (region && !SetWindowRgn(popup,region,TRUE)) DeleteObject(region);
}
void PaintFrame(HWND popup,HDC supplied=nullptr) {
    RECT bounds{},client{};
    if (!GetWindowRect(popup,&bounds) || !GetClientRect(popup,&client)) return;
    MapWindowPoints(popup,nullptr,reinterpret_cast<POINT*>(&client),2);
    OffsetRect(&client,-bounds.left,-bounds.top);
    const SIZE size{bounds.right-bounds.left,bounds.bottom-bounds.top};
    const auto dc=supplied ? supplied : GetWindowDC(popup);
    if (!dc) return;
    const bool charcoal=GetPropW(popup,toneProperty) != nullptr;
    const bool light=GetPropW(popup,lightProperty) != nullptr;
    const int saved=SaveDC(dc);
    // Replace the rectangular system edge before painting the rounded outline.
    ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom);
    const RECT frame{0,0,size.cx,size.cy};
    SetDCBrushColor(dc,light ? lightBackground : charcoal ? charcoalBackground : menuBackground);
    FillRect(dc,&frame,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    RestoreDC(dc,saved);
    if (!charcoal && !light) PaintPopupBorder(dc,size,GetDpiForWindow(popup));
    else {
        const auto region=PopupRegion(size,GetDpiForWindow(popup));
        if (region) {
            const int borderSaved=SaveDC(dc);
            SetDCBrushColor(dc,light ? lightBorder : charcoalBorder);
            FrameRgn(dc,region,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)),1,1);
            RestoreDC(dc,borderSaved);
            DeleteObject(region);
        }
    }
    if (!supplied) ReleaseDC(popup,dc);
}
LRESULT CALLBACK FrameProc(HWND popup,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR id,DWORD_PTR data) {
    auto& frame=*reinterpret_cast<PopupFrame*>(data);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(popup,FrameProc,id);
        RemovePropW(popup,frameProperty);
        delete &frame;
        return DefSubclassProc(popup,message,wParam,lParam);
    }
    if (message == WM_NCPAINT) { PaintFrame(popup); return 0; }
    const auto result=DefSubclassProc(popup,message,wParam,lParam);
    if (message == WM_WINDOWPOSCHANGED || message == WM_DPICHANGED) ResizeFrame(popup,frame);
    if (message == WM_PAINT || message == WM_WINDOWPOSCHANGED) PaintFrame(popup);
    if (message == WM_PRINT && (lParam & PRF_NONCLIENT)) PaintFrame(popup,reinterpret_cast<HDC>(wParam));
    return result;
}

const wchar_t* Glyph(std::wstring_view name) {
    if (name.find(L"重命名") != name.npos) return L"\uE8AC";
    if (name.find(L"新建") != name.npos || name.find(L"添加") != name.npos) return L"\uE710";
    if (name.find(L"样式") != name.npos || name.find(L"外观") != name.npos) return L"\uE790";
    if (name.find(L"锁定") != name.npos) return L"\uE72E";
    if (name.find(L"显示器") != name.npos) return L"\uE7F4";
    if (name.find(L"文件夹") != name.npos) return L"\uE8B7";
    if (name.find(L"设置") != name.npos) return L"\uE713";
    if (name.find(L"置顶") != name.npos) return L"\uE840";
    if (name.find(L"整理") != name.npos) return L"\uE8A5";
    if (name.find(L"退出") != name.npos) return L"\uE7E8";
    if (name.find(L"关闭") != name.npos) return L"\uE7E8";
    if (name.find(L"页面") != name.npos || name.find(L"桌面页") != name.npos) return L"\uE8F1";
    if (name.find(L"查看") != name.npos) return L"\uE890";
    if (name.find(L"排序") != name.npos) return L"\uE8CB";
    if (name.find(L"折叠") != name.npos || name.find(L"展开") != name.npos) return L"\uE70E";
    return L"";
}
}
void PaintPopupBorder(HDC dc,SIZE size,UINT dpi) {
    if (size.cx <= 0 || size.cy <= 0) return;
    const auto region=PopupRegion(size,dpi);
    if (!region) return;
    const int saved=SaveDC(dc);
    SetDCBrushColor(dc,menuBorder);
    FrameRgn(dc,region,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)),1,1);
    RestoreDC(dc,saved);
    DeleteObject(region);
}
Theme::~Theme() {
    if (font) DeleteObject(font);
    if (icons) DeleteObject(icons);
    if (background) DeleteObject(background);
}
int Theme::Scale(int value) const { return MulDiv(value,dpi,96); }
const Theme::Row* Theme::Find(ULONG_PTR pointer) const {
    for (const auto& [key,row] : rows) if (reinterpret_cast<ULONG_PTR>(row.get()) == pointer) return row.get();
    return nullptr;
}
void Theme::Refresh(HWND owner,HMENU menu) {
    const UINT current = GetDpiForWindow(owner);
    if (!font || current != dpi) {
        dpi = current;
        if (font) DeleteObject(font);
        if (icons) DeleteObject(icons);
        font = CreateFontW(-Scale(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        icons = CreateFontW(-Scale(17),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe MDL2 Assets");
    }
    if (!background) background = CreateSolidBrush(RGB(13,43,105));
    const COLORREF wanted=light ? lightBackground : charcoal ? RGB(32,36,44) : RGB(13,43,105);
    if (!background || wanted != fill) {
        if (background) DeleteObject(background);
        fill=wanted;
        background=CreateSolidBrush(fill);
    }
    MENUINFO info{};
    info.cbSize=sizeof(info);
    info.fMask=MIM_BACKGROUND;
    info.hbrBack=background;
    SetMenuInfo(menu,&info);
    for (int index=0; index<GetMenuItemCount(menu); ++index) {
        wchar_t label[256]{};
        MENUITEMINFOW item{};
        item.cbSize=sizeof(item);
        item.fMask=MIIM_FTYPE | MIIM_STRING | MIIM_SUBMENU;
        item.dwTypeData=label;
        item.cch=static_cast<UINT>(std::size(label));
        if (!GetMenuItemInfoW(menu,index,TRUE,&item)) continue;
        auto& row=rows[{menu,index}];
        if (!row) row=std::make_unique<Row>();
        const auto text = label[0] || !(item.fType & MFT_OWNERDRAW) ? std::wstring(label) : row->label;
        *row={text,(item.fType & MFT_SEPARATOR) != 0,item.hSubMenu != nullptr};
        item.fMask=MIIM_FTYPE | MIIM_DATA;
        item.fType |= MFT_OWNERDRAW;
        item.dwItemData=reinterpret_cast<ULONG_PTR>(row.get());
        SetMenuItemInfoW(menu,index,TRUE,&item);
    }
}
bool Theme::Measure(MEASUREITEMSTRUCT& item) const {
    if (item.CtlType != ODT_MENU) return false;
    const auto* row=Find(item.itemData);
    if (!row) return false;
    const auto dc=GetDC(nullptr);
    const auto old=SelectObject(dc,font);
    SIZE text{};
    GetTextExtentPoint32W(dc,row->label.c_str(),static_cast<int>(row->label.size()),&text);
    SelectObject(dc,old);
    ReleaseDC(nullptr,dc);
    item.itemWidth=static_cast<UINT>(std::max<LONG>(Scale(176),text.cx+Scale(70)));
    item.itemHeight=Scale(row->separator ? 9 : 36);
    return true;
}
void Theme::Round(HWND popup) const {
    wchar_t type[32]{};
    if (!popup || !GetClassNameW(popup,type,32) || lstrcmpW(type,L"#32768") != 0) return;
    // The taskbar is also topmost and otherwise covers the last rows.
    SetWindowPos(popup,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (GetPropW(popup,frameProperty)) return;
    auto frame=std::make_unique<PopupFrame>();
    if (!SetPropW(popup,frameProperty,frame.get())) return;
    if (!SetWindowSubclass(popup,FrameProc,frameSubclass,reinterpret_cast<DWORD_PTR>(frame.get()))) {
        RemovePropW(popup,frameProperty);
        return;
    }
    if (charcoal) SetPropW(popup,toneProperty,reinterpret_cast<HANDLE>(1));
    if (light) SetPropW(popup,lightProperty,reinterpret_cast<HANDLE>(1));
    auto& attached=*frame.release();
    ResizeFrame(popup,attached);
    const BOOL dark=light ? FALSE : TRUE;
    const COLORREF border=RGB(13,43,105);
    DwmSetWindowAttribute(popup,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    const COLORREF edge=light ? lightBackground : charcoal ? RGB(32,36,44) : border;
    DwmSetWindowAttribute(popup,DWMWA_BORDER_COLOR,&edge,sizeof(edge));
    PaintFrame(popup);
}
void Theme::RoundVisible(HWND owner) const {
    struct Search { DWORD thread; const Theme* theme; };
    Search search{GetWindowThreadProcessId(owner, nullptr), this};
    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(parameter);
        DWORD thread = 0;
        GetWindowThreadProcessId(window, &thread);
        wchar_t type[32]{};
        if (thread == search.thread && IsWindowVisible(window) &&
            GetClassNameW(window, type, 32) && lstrcmpW(type, L"#32768") == 0)
            search.theme->Round(window);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
}
bool Theme::Draw(const DRAWITEMSTRUCT& item) const {
    if (item.CtlType != ODT_MENU) return false;
    const auto* row=Find(item.itemData);
    if (!row) return false;
    const int saved=SaveDC(item.hDC);
    FillRect(item.hDC,&item.rcItem,background);
    SelectObject(item.hDC,GetStockObject(DC_BRUSH));
    SelectObject(item.hDC,GetStockObject(NULL_PEN));
    if (row->separator) {
        RECT line=item.rcItem;
        line.left+=Scale(12); line.right-=Scale(12);
        line.top=(line.top+line.bottom)/2; line.bottom=line.top+1;
        SetDCBrushColor(item.hDC,light ? RGB(226,229,235) : charcoal ? RGB(58,64,76) : RGB(43,68,124));
        FillRect(item.hDC,&line,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    } else {
        if (item.itemState & ODS_SELECTED) {
            SetDCBrushColor(item.hDC,light ? RGB(232,236,242) : charcoal ? RGB(55,62,76) : RGB(37,75,151));
            RECT hover=item.rcItem;
            InflateRect(&hover,-Scale(4),-Scale(2));
            RoundRect(item.hDC,hover.left,hover.top,hover.right,hover.bottom,Scale(8),Scale(8));
        }
        SetBkMode(item.hDC,TRANSPARENT);
        const COLORREF muted=light ? RGB(120,128,142) : charcoal ? RGB(145,152,166) : RGB(126,149,183);
        const COLORREF ink=light ? RGB(32,36,44) : RGB(241,246,255);
        SetTextColor(item.hDC,item.itemState & (ODS_DISABLED | ODS_GRAYED) ? muted : ink);
        RECT icon=item.rcItem;
        icon.left+=Scale(12); icon.right=icon.left+Scale(23);
        SelectObject(item.hDC,icons);
        DrawTextW(item.hDC,item.itemState & ODS_CHECKED ? L"\uE73E" : Glyph(row->label),-1,&icon,DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        RECT text=item.rcItem;
        text.left+=Scale(43); text.right-=Scale(22);
        SelectObject(item.hDC,font);
        DrawTextW(item.hDC,row->label.c_str(),-1,&text,DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        if (row->submenu) {
            RECT arrow=item.rcItem;
            arrow.left=arrow.right-Scale(22);
            SelectObject(item.hDC,icons);
            DrawTextW(item.hDC,L"\uE76C",-1,&arrow,DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        }
    }
    RestoreDC(item.hDC,saved);
    return true;
}
}
