#include "item_selection.h"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <utility>

namespace selection {
namespace {
constexpr UINT_PTR subclassId = 84;
constexpr UINT_PTR scrollTimer = 84;
constexpr wchar_t property[] = L"DeskFences.ItemSelection";
struct State {
    Geometry geometry;
    bool dragging = false;
    bool control = false;
    bool additive = false;
    POINT start{}, end{};
    int offset = 0;
    std::vector<bool> baseline;
    std::pair<int,int> previousRows{};
    int pressedItem = -1;
    bool selectOnRelease = false;
    bool reordering = false;
    int clickedItem = -1;
    POINT clickedAt{};
    ULONGLONG clickedAtTime = 0;
};
void CancelItemPress(HWND list,State& state) {
    if (state.pressedItem < 0) return;
    state.pressedItem = -1;
    state.selectOnRelease = false;
    if (GetCapture() == list) ReleaseCapture();
}
// Ends an item's travel inside its fence. On a release the fence is asked to put the item down
// where the pointer is; otherwise the move is given up.
void EndReorder(HWND list,State& state,int x,int y,bool drop) {
    if (!state.reordering) return;
    state.reordering = false;
    state.geometry.moveItem(drop ? -3 : -2,x,y);
    CancelItemPress(list,state);
}
void Notify(HWND list) {
    InvalidateRect(list,nullptr,FALSE);
    PostMessageW(GetParent(list),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(list),LBN_SELCHANGE),reinterpret_cast<LPARAM>(list));
}
bool ShellHosted(HWND window) {
    for (HWND parent = GetParent(window); parent; parent = GetParent(parent)) {
        wchar_t name[32]{};
        if (!GetClassNameW(parent, name, 32)) continue;
        if (!lstrcmpW(name, L"WorkerW") || !lstrcmpW(name, L"Progman") ||
            !lstrcmpW(name, L"SHELLDLL_DefView")) return true;
    }
    return false;
}
RECT Rectangle(const State& state) {
    const LONG startY = state.start.y - (state.geometry.offset() - state.offset);
    return {std::min(state.start.x,state.end.x),std::min(startY,state.end.y),
        std::max(state.start.x,state.end.x),std::max(startY,state.end.y)};
}
// Both views enumerate fixed-height rows in top-to-bottom order.
std::pair<int,int> Rows(const State& state,int count,LONG top,LONG bottom) {
    const auto boundary = [&](bool end) {
        int low = 0, high = count;
        while (low < high) {
            const int mid = low + (high-low)/2;
            const RECT item = state.geometry.item(mid);
            if (end ? item.top < bottom : item.bottom <= top) low = mid+1;
            else high = mid;
        }
        return low;
    };
    return {boundary(false),boundary(true)};
}
void Update(HWND list,State& state) {
    const auto rect = Rectangle(state);
    const int count = static_cast<int>(SendMessageW(list,LB_GETCOUNT,0,0));
    const auto rows = Rows(state,count,rect.top,rect.bottom);
    const auto previous = std::exchange(state.previousRows,rows);
    const int first = previous.first == previous.second ? rows.first : std::min(rows.first,previous.first);
    for (int index=first; index<std::max(rows.second,previous.second); ++index) {
        const auto bounds = state.geometry.item(index);
        RECT intersection{};
        const bool hit = IntersectRect(&intersection,&rect,&bounds) != FALSE;
        const bool before = static_cast<std::size_t>(index) < state.baseline.size() && state.baseline[index];
        const bool selected = state.control ? before != hit : hit || (state.additive && before);
        if ((SendMessageW(list,LB_GETSEL,index,0) > 0) != selected)
            SendMessageW(list,LB_SETSEL,selected,index);
    }
    Notify(list);
}
void End(HWND list,State& state,bool restore) {
    if (!state.dragging) return;
    state.dragging = false;
    KillTimer(list,scrollTimer);
    if (restore) {
        for (std::size_t index=0; index<state.baseline.size(); ++index)
            SendMessageW(list,LB_SETSEL,state.baseline[index],index);
    }
    state.baseline.clear();
    if (GetCapture() == list) ReleaseCapture();
    Notify(list);
}
void Paint(HWND list,const State& state) {
    if (!state.dragging) return;
    auto rect = Rectangle(state);
    const auto viewport = state.geometry.viewport();
    if (!IntersectRect(&rect,&rect,&viewport)) return;
    const auto dc = GetDC(list);
    const auto memory = CreateCompatibleDC(dc);
    const auto bitmap = CreateCompatibleBitmap(dc,1,1);
    const auto old = SelectObject(memory,bitmap);
    SetPixel(memory,0,0,RGB(56,174,240));
    AlphaBlend(dc,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
        memory,0,0,1,1,BLENDFUNCTION{AC_SRC_OVER,0,45,0});
    const auto brush = CreateSolidBrush(RGB(74,194,248));
    FrameRect(dc,&rect,brush);
    DeleteObject(brush);
    SelectObject(memory,old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(list,dc);
}
LRESULT CALLBACK Proc(HWND list,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR id,DWORD_PTR data) {
    auto& state = *reinterpret_cast<State*>(data);
    if (message == LB_SETCURSEL) {
        SendMessageW(list,LB_SETSEL,FALSE,-1);
        const int index = static_cast<int>(wParam);
        if (index < 0 || index >= SendMessageW(list,LB_GETCOUNT,0,0)) return LB_ERR;
        SendMessageW(list,LB_SETSEL,TRUE,index);
        SendMessageW(list,LB_SETCARETINDEX,index,FALSE);
        SendMessageW(list,LB_SETANCHORINDEX,index,0);
        return index;
    }
    if (message == LB_GETCURSEL) {
        if (SendMessageW(list,LB_GETSELCOUNT,0,0) <= 0) return LB_ERR;
        const auto caret = SendMessageW(list,LB_GETCARETINDEX,0,0);
        if (SendMessageW(list,LB_GETSEL,caret,0) > 0) return caret;
        int first = 0;
        return SendMessageW(list,LB_GETSELITEMS,1,reinterpret_cast<LPARAM>(&first)) > 0 ? first : LB_ERR;
    }
    if (message == WM_KEYDOWN && wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SendMessageW(list,LB_SETSEL,TRUE,-1);
        Notify(list);
        return 0;
    }
    if (message == WM_KEYDOWN && wParam == VK_ESCAPE && state.dragging) { End(list,state,true); return 0; }
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
        const POINT point{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
        const auto viewport = state.geometry.viewport();
        if (!PtInRect(&viewport,point)) return DefSubclassProc(list,message,wParam,lParam);
        const int count = static_cast<int>(SendMessageW(list,LB_GETCOUNT,0,0));
        int hit = -1;
        const auto [first,last] = Rows(state,count,point.y,point.y+1);
        for (int index=first; index<last; ++index) {
            const auto rect = state.geometry.item(index);
            if (PtInRect(&rect,point)) { hit=index; break; }
        }
        // On the desktop the list must not take focus: Explorer then raises its icon view
        // over every fence. The fence window takes it instead, and acts on the keys itself.
        SetFocus(ShellHosted(list) ? GetParent(list) : list);
        if (hit >= 0) {
            // A click the desktop host ate comes back as a second WM_LBUTTONDOWN, not a double-click.
            const UINT dpi = GetDpiForWindow(list);
            const bool repeated = message == WM_LBUTTONDOWN && state.clickedItem == hit &&
                GetTickCount64() - state.clickedAtTime <= GetDoubleClickTime() &&
                std::abs(point.x - state.clickedAt.x) <= GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi) &&
                std::abs(point.y - state.clickedAt.y) <= GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi);
            if (message == WM_LBUTTONDBLCLK || repeated) {
                state.clickedItem = -1;
                CancelItemPress(list,state);
                Choose(list,hit,wParam);
                // A posted command is dropped when this click is itself a posted replay of a click
                // the desktop host ate. The fence is waiting on this call, so deliver it now.
                SendMessageW(GetParent(list),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(list),LBN_DBLCLK),reinterpret_cast<LPARAM>(list));
            } else {
                state.clickedItem = hit;
                state.clickedAt = point;
                state.clickedAtTime = GetTickCount64();
                const bool keepGroup = state.geometry.dragItems && !(wParam & (MK_CONTROL | MK_SHIFT)) &&
                    SendMessageW(list,LB_GETSEL,hit,0) > 0 && SendMessageW(list,LB_GETSELCOUNT,0,0) > 1;
                if (!keepGroup) Choose(list,hit,wParam);
                if (state.geometry.dragItems && SendMessageW(list,LB_GETSEL,hit,0) > 0) {
                    state.pressedItem = hit;
                    state.selectOnRelease = keepGroup;
                    state.start = point;
                    SetCapture(list);
                }
            }
        } else {
            state.control = (wParam & MK_CONTROL) != 0;
            state.additive = (wParam & MK_SHIFT) != 0;
            state.start = state.end = point;
            state.offset = state.geometry.offset();
            state.previousRows = {};
            state.baseline.assign(count,false);
            for (const int index : Indices(list)) state.baseline[index] = true;
            if (!state.control && !state.additive) SendMessageW(list,LB_SETSEL,FALSE,-1);
            state.dragging = true;
            SetCapture(list);
            SetTimer(list,scrollTimer,40,nullptr);
            Notify(list);
        }
        return 0;
    }
    // A list box only raises WM_CONTEXTMENU from a button the system delivered. A click the
    // desktop host ate and posted back never does, so ask for the menu here. The press itself
    // must not open it: the button is still down, and releasing it would close the menu at once.
    if (message == WM_RBUTTONUP) {
        const POINT point{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
        const auto viewport = state.geometry.viewport();
        if (!PtInRect(&viewport,point)) return DefSubclassProc(list,message,wParam,lParam);
        POINT screen = point;
        ClientToScreen(list,&screen);
        SendMessageW(GetParent(list),WM_CONTEXTMENU,reinterpret_cast<WPARAM>(list),MAKELPARAM(screen.x,screen.y));
        return 0;
    }
    // The pointer moves an item inside the fence: show where it will land, and on release let
    // the fence put it there. Leaving the fence turns the move into a drag out of it. This comes
    // before the press below, which would otherwise keep taking the pointer as a press that
    // has not yet left the fence.
    if (message == WM_MOUSEMOVE && state.reordering) {
        if (!state.geometry.moveItem(-1, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
            const auto dragItems = state.geometry.dragItems;
            EndReorder(list,state,0,0,false);
            dragItems();
        }
        return 0;
    }
    if (message == WM_MOUSEMOVE && state.pressedItem >= 0 && GetCapture() == list && (wParam & MK_LBUTTON)) {
        const UINT dpi = GetDpiForWindow(list);
        if (std::abs(GET_X_LPARAM(lParam) - state.start.x) >= GetSystemMetricsForDpi(SM_CXDRAG,dpi) ||
            std::abs(GET_Y_LPARAM(lParam) - state.start.y) >= GetSystemMetricsForDpi(SM_CYDRAG,dpi)) {
            const auto dragItems = state.geometry.dragItems;
            // A press inside its own fence may reorder before it becomes a drag out.
            if (state.geometry.moveItem && state.geometry.moveItem(state.pressedItem, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
                state.reordering = true;
                return 0;
            }
            CancelItemPress(list,state);
            dragItems();
        }
        return 0;
    }
    if (message == WM_LBUTTONUP && state.reordering) { EndReorder(list,state,GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam),true); return 0; }
    if ((message == WM_CANCELMODE || message == WM_CAPTURECHANGED) && state.reordering) {
        EndReorder(list,state,0,0,false);
        return 0;
    }
    if (message == WM_KEYDOWN && state.reordering) {
        if (wParam == VK_ESCAPE) EndReorder(list,state,0,0,false);
        return 0;
    }
    if (message == WM_LBUTTONUP && state.pressedItem >= 0) {
        const auto item = state.pressedItem;
        const bool select = state.selectOnRelease;
        CancelItemPress(list,state);
        if (select) Choose(list,item,0);
        return 0;
    }
    if (message == WM_KEYDOWN && wParam == VK_ESCAPE && state.pressedItem >= 0) {
        CancelItemPress(list,state);
        return 0;
    }
    if (message == WM_MOUSEMOVE && state.dragging) {
        state.end = {GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
        Update(list,state);
        return 0;
    }
    if (message == WM_TIMER && wParam == scrollTimer && state.dragging) {
        const auto viewport = state.geometry.viewport();
        if (state.end.y < viewport.top || state.end.y >= viewport.bottom) {
            state.geometry.scroll(state.end.y < viewport.top ? -1 : 1);
            Update(list,state);
        }
        return 0;
    }
    if (message == WM_LBUTTONUP && state.dragging) { End(list,state,false); return 0; }
    if (message == WM_CANCELMODE || message == WM_CAPTURECHANGED || message == LB_RESETCONTENT ||
        message == LB_DELETESTRING || message == LB_INSERTSTRING) {
        CancelItemPress(list,state);
        End(list,state,false);
    }
    if (message == WM_PAINT) {
        const auto result = DefSubclassProc(list,message,wParam,lParam);
        Paint(list,state);
        return result;
    }
    if (message == WM_NCDESTROY) {
        KillTimer(list,scrollTimer);
        RemoveWindowSubclass(list,Proc,id);
        RemovePropW(list,property);
        delete &state;
    }
    return DefSubclassProc(list,message,wParam,lParam);
}
}
bool Install(HWND list,Geometry geometry) {
    if (GetPropW(list,property)) return true;
    auto* state = new State{};
    state->geometry = std::move(geometry);
    if (SetPropW(list,property,state)) {
        if (SetWindowSubclass(list,Proc,subclassId,reinterpret_cast<DWORD_PTR>(state))) return true;
        RemovePropW(list,property);
    }
    delete state;
    return false;
}
bool Active(HWND list) {
    const auto* state = static_cast<State*>(GetPropW(list,property));
    return state && state->dragging;
}
std::vector<int> Indices(HWND list) {
    const int count = static_cast<int>(SendMessageW(list,LB_GETSELCOUNT,0,0));
    std::vector<int> result(static_cast<std::size_t>(std::max(0,count)));
    if (count > 0) SendMessageW(list,LB_GETSELITEMS,count,reinterpret_cast<LPARAM>(result.data()));
    return result;
}
void Choose(HWND list,int index,WPARAM modifiers) {
    const int count = static_cast<int>(SendMessageW(list,LB_GETCOUNT,0,0));
    if (index < 0 || index >= count) return;
    if (modifiers & MK_SHIFT) {
        const int anchor = std::clamp(static_cast<int>(SendMessageW(list,LB_GETANCHORINDEX,0,0)),0,count-1);
        if (!(modifiers & MK_CONTROL)) SendMessageW(list,LB_SETSEL,FALSE,-1);
        SendMessageW(list,LB_SELITEMRANGE,TRUE,MAKELPARAM(std::min(anchor,index),std::max(anchor,index)));
    } else {
        const bool selected = SendMessageW(list,LB_GETSEL,index,0) > 0;
        if (!(modifiers & MK_CONTROL)) SendMessageW(list,LB_SETSEL,FALSE,-1);
        SendMessageW(list,LB_SETSEL,!(modifiers & MK_CONTROL) || !selected,index);
        SendMessageW(list,LB_SETANCHORINDEX,index,0);
    }
    SendMessageW(list,LB_SETCARETINDEX,index,FALSE);
    Notify(list);
}
}
