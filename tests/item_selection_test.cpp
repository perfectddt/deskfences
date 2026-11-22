#include "item_selection.h"
#include "menu_style.h"
#include <commctrl.h>
#include <windowsx.h>
#include <iostream>
#include <algorithm>

namespace {
struct PopupCheck {
    menus::Theme& theme;
    bool painted=false;
    HWND window=nullptr;
};
LRESULT CALLBACK CheckPopup(HWND owner,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR,DWORD_PTR data) {
    auto& check=*reinterpret_cast<PopupCheck*>(data);
    if (message == WM_MEASUREITEM && check.theme.Measure(*reinterpret_cast<MEASUREITEMSTRUCT*>(lParam))) return TRUE;
    if (message == WM_DRAWITEM && check.theme.Draw(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam))) return TRUE;
    if (message == WM_ENTERIDLE && wParam == MSGF_MENU) {
        const auto popup=reinterpret_cast<HWND>(lParam);
        check.window=popup;
        check.theme.Round(popup);
        RECT bounds{};
        GetWindowRect(popup,&bounds);
        const auto screen=GetDC(nullptr);
        const auto dc=CreateCompatibleDC(screen);
        const auto bitmap=CreateCompatibleBitmap(screen,bounds.right-bounds.left,bounds.bottom-bounds.top);
        ReleaseDC(nullptr,screen);
        if (dc && bitmap) {
            const auto old=SelectObject(dc,bitmap);
            SendMessageW(popup,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND);
            const auto color=GetPixel(dc,(bounds.right-bounds.left)/2,0);
            check.painted=color == RGB(70,96,155) && GetPropW(popup,L"DeskFences.MenuFrame");
            if (!check.painted) {
                wchar_t type[32]{};
                GetClassNameW(popup,type,32);
                std::cerr << "Popup " << popup << " size " << bounds.right-bounds.left << " x " << bounds.bottom-bounds.top
                    << " edge pixel " << color << " attached " << (GetPropW(popup,L"DeskFences.MenuFrame") != nullptr) << '\n';
                std::wcerr << type << '\n';
            }
            SelectObject(dc,old);
        }
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        EndMenu();
        return 0;
    }
    return DefSubclassProc(owner,message,wParam,lParam);
}

bool BorderConnected(UINT dpi) {
    constexpr int width=220,height=160;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    void* pixels=nullptr;
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    const auto dc=CreateCompatibleDC(nullptr);
    if (!bitmap || !dc) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return false;
    }
    const auto previous=SelectObject(dc,bitmap);
    std::fill_n(static_cast<DWORD*>(pixels),width*height,0);
    menus::PaintPopupBorder(dc,{width,height},dpi);
    GdiFlush();
    const auto* data=static_cast<const DWORD*>(pixels);
    const DWORD color=(70u << 16) | (96u << 8) | 155u;
    std::vector<int> border;
    for (int index=0; index<width*height; ++index) if (data[index] == color) border.push_back(index);
    std::vector<bool> visited(width*height,false);
    std::vector<int> connected;
    if (!border.empty()) { connected.push_back(border.front()); visited[border.front()]=true; }
    for (std::size_t index=0; index<connected.size(); ++index) {
        const int x=connected[index]%width,y=connected[index]/width;
        for (int dy=-1; dy<=1; ++dy) for (int dx=-1; dx<=1; ++dx) {
            const int nextX=x+dx,nextY=y+dy;
            if (nextX < 0 || nextX >= width || nextY < 0 || nextY >= height) continue;
            const int next=nextY*width+nextX;
            if (data[next] == color && !visited[next]) { visited[next]=true; connected.push_back(next); }
        }
    }
    const bool edges = data[width/2] == color && data[(height/2)*width] == color &&
        (data[(height/2)*width+width-1] == color || data[(height/2)*width+width-2] == color) &&
        (data[(height-1)*width+width/2] == color || data[(height-2)*width+width/2] == color);
    const bool passed=edges && border.size() > 500 && connected.size() == border.size() && data[0] == 0;
    SelectObject(dc,previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return passed;
}
}

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    const auto parent = CreateWindowExW(0,L"STATIC",L"Selection test",WS_OVERLAPPED,
        0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    const auto list = CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD | LBS_EXTENDEDSEL | LBS_HASSTRINGS,
        0,0,300,220,parent,reinterpret_cast<HMENU>(100),GetModuleHandleW(nullptr),nullptr);
    if (!parent || !list) return 1;
    for (const auto* name : {L"one",L"two",L"three",L"four"}) SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
    int offset = 0;
    int drags = 0;
    std::vector<int> dragged;
    int geometryReads = 0;
    bool passed = selection::Install(list,{
        [&offset,&geometryReads](int index) -> RECT { ++geometryReads; return {20,10+index*45-offset,200,45+index*45-offset}; },
        []() -> RECT { return {0,0,290,220}; },
        [&offset] { return offset; },
        [&offset](int direction) { offset += direction*45; },
        [&] { ++drags; dragged = selection::Indices(list); }});
    const auto check = [&passed](bool condition,const char* message) {
        if (!condition) { std::cerr << message << '\n'; passed=false; }
    };
    selection::Choose(list,0,0);
    selection::Choose(list,2,MK_CONTROL);
    check(selection::Indices(list) == std::vector<int>({0,2}),"Ctrl click must keep the previous selection.");
    selection::Choose(list,0,MK_CONTROL);
    check(selection::Indices(list) == std::vector<int>({2}),"Ctrl click must toggle the clicked item.");
    selection::Choose(list,3,MK_SHIFT);
    check(selection::Indices(list) == std::vector<int>({0,1,2,3}),"Shift click must use the original range anchor.");
    SendMessageW(list,LB_SETCURSEL,2,0);
    check(selection::Indices(list) == std::vector<int>({2}) && SendMessageW(list,LB_GETCURSEL,0,0) == 2,
        "Existing single-selection callers must still select exactly one item.");
    SendMessageW(list,LB_SETCURSEL,-1,0);
    check(SendMessageW(list,LB_GETCURSEL,0,0) == LB_ERR,"An empty selection must report LB_ERR.");
    SendMessageW(list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(5,5));
    SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(210,89));
    check(selection::Active(list) && selection::Indices(list) == std::vector<int>({0,1}),
        "Marquee selection must intersect each item geometry.");
    SendMessageW(list,WM_LBUTTONUP,0,MAKELPARAM(210,89));
    check(!selection::Active(list),"Releasing the mouse must stop marquee selection.");
    SendMessageW(list,WM_LBUTTONDOWN,MK_LBUTTON | MK_CONTROL,MAKELPARAM(5,5));
    SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON | MK_CONTROL,MAKELPARAM(210,44));
    check(selection::Indices(list) == std::vector<int>({1}),"Ctrl marquee must toggle intersecting items.");
    SendMessageW(list,WM_KEYDOWN,VK_ESCAPE,0);
    check(selection::Indices(list) == std::vector<int>({0,1}),"Escape must restore the selection before the marquee.");
    SendMessageW(list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(5,5));
    SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(210,240));
    SendMessageW(list,WM_TIMER,84,0);
    check(offset == 45 && selection::Indices(list).size() == 4,"Marquee scrolling must preserve content-space geometry.");
    SendMessageW(list,WM_CANCELMODE,0,0);
    check(!selection::Active(list),"A page-switch chord must cancel the marquee capture.");

    offset = 0;
    selection::Choose(list,0,0);
    selection::Choose(list,1,MK_CONTROL);
    const auto down = [&] { SendMessageW(list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(40,25)); };
    const auto move = [&] { SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(80,65)); };
    down();
    SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(41,25));
    check(drags == 0,"Small pointer movements must not start a file drag.");
    move();
    move();
    check(drags == 1 && dragged == std::vector<int>({0,1}),"One file drag must preserve the selected group.");
    down();
    SendMessageW(list,WM_LBUTTONUP,0,MAKELPARAM(40,25));
    check(selection::Indices(list) == std::vector<int>({0}),"A plain click must still select only the clicked item.");
    down();
    SendMessageW(list,WM_CANCELMODE,0,0);
    move();
    check(drags == 1,"Cancelling a file press must prevent a later drag.");

    for (int index=4; index<4096; ++index) SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"item"));
    offset = 4000*45;
    geometryReads = 0;
    SendMessageW(list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(5,5));
    SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(210,89));
    check(selection::Indices(list) == std::vector<int>({4000,4001}),"Marquee must find rows deep into a large list.");
    SendMessageW(list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(210,44));
    check(selection::Indices(list) == std::vector<int>({4000}),"Shrinking the marquee must clear rows left behind.");
    check(geometryReads < 100,"Three pointer events in a large list must inspect fewer than 100 item rectangles.");
    std::cout << "4096 items, three marquee events: " << geometryReads << " rectangle queries\n";
    SendMessageW(list,WM_LBUTTONUP,0,MAKELPARAM(210,44));

    const auto menu=CreatePopupMenu();
    const auto child=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,134,L"重命名一个包含足够文字的围栏以检查重复打开菜单时的文本宽度");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(child),L"围栏样式");
    menus::Theme theme;
    theme.Refresh(parent,menu);
    theme.Refresh(parent,menu);
    MENUITEMINFOW item{};
    item.cbSize=sizeof(item);
    item.fMask=MIIM_DATA | MIIM_FTYPE;
    GetMenuItemInfoW(menu,0,TRUE,&item);
    MEASUREITEMSTRUCT measure{};
    measure.CtlType=ODT_MENU;
    measure.itemData=item.dwItemData;
    check((item.fType & MFT_OWNERDRAW) && theme.Measure(measure) && measure.itemHeight >= 36 && measure.itemWidth > 300,
        "Themed menus must retain their row data when reopened.");
    check(menus::Contains(menu,child) && !menus::Contains(child,menu),"Only menus belonging to the fence may be themed.");
    for (const UINT dpi : {96u,144u,192u})
        check(BorderConnected(dpi),"Popup border corners and straight edges must form one connected outline at every DPI.");
    PopupCheck popupCheck{theme};
    SetWindowSubclass(parent,CheckPopup,86,reinterpret_cast<DWORD_PTR>(&popupCheck));
    SetTimer(parent,86,2000,[](HWND,UINT,UINT_PTR,DWORD) { EndMenu(); });
    TrackPopupMenu(menu,TPM_RETURNCMD,20,20,0,parent,nullptr);
    KillTimer(parent,86);
    RemoveWindowSubclass(parent,CheckPopup,86);
    check(popupCheck.painted,"A real native popup must paint the custom border through its normal menu entry point.");
    check(!IsWindow(popupCheck.window) || !GetPropW(popupCheck.window,L"DeskFences.MenuFrame"),
        "Closing the native menu must release its frame state.");
    DestroyMenu(menu);
    DestroyWindow(parent);
    return passed ? 0 : 1;
}
