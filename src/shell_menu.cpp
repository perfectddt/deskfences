#include "shell_menu.h"
#include "desktop.h"
#include "dialog_style.h"
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <filesystem>
namespace shellmenu {
namespace {
struct Context { IContextMenu3* third=nullptr; IContextMenu2* second=nullptr; };
struct Rename { std::filesystem::path source; std::wstring result; };
INT_PTR CALLBACK RenameProc(HWND dialog,UINT message,WPARAM wParam,LPARAM lParam) {
    if(message == WM_INITDIALOG) {
        auto& rename=*reinterpret_cast<Rename*>(lParam);
        SetWindowLongPtrW(dialog,DWLP_USER,lParam);
        SetDlgItemTextW(dialog,721,rename.source.filename().c_str());
        SendDlgItemMessageW(dialog,721,EM_SETSEL,0,-1);
        SetFocus(GetDlgItem(dialog,721));
        return FALSE;
    }
    auto* rename=reinterpret_cast<Rename*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message != WM_COMMAND || !rename) return FALSE;
    if(LOWORD(wParam) == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    if(LOWORD(wParam) == IDOK) {
        const int length=GetWindowTextLengthW(GetDlgItem(dialog,721));
        std::wstring name(static_cast<std::size_t>(length)+1,L'\0');
        GetDlgItemTextW(dialog,721,name.data(),length+1);
        name.resize(length);
        if(name.empty() || name == L"." || name == L".." || name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) {
            SetDlgItemTextW(dialog,722,L"请输入有效的文件名。");
            return TRUE;
        }
        IFileOperation* operation=nullptr;
        IShellItem* item=nullptr;
        HRESULT result=CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&operation));
        if(SUCCEEDED(result)) result=SHCreateItemFromParsingName(rename->source.c_str(),nullptr,IID_PPV_ARGS(&item));
        BOOL aborted=TRUE;
        if(SUCCEEDED(result)) {
            operation->SetOwnerWindow(dialog);
            operation->SetOperationFlags(FOF_ALLOWUNDO);
            result=operation->RenameItem(item,name.c_str(),nullptr);
            if(SUCCEEDED(result)) result=operation->PerformOperations();
            operation->GetAnyOperationsAborted(&aborted);
        }
        if(item) item->Release();
        if(operation) operation->Release();
        const auto destination=rename->source.parent_path()/name;
        if(SUCCEEDED(result) && !aborted && GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) {
            rename->result=destination.native();
            EndDialog(dialog,IDOK);
        } else SetDlgItemTextW(dialog,722,L"重命名未完成，请检查名称和文件权限。");
        return TRUE;
    }
    return FALSE;
}
LRESULT CALLBACK Messages(HWND window,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR id,DWORD_PTR data) {
    const auto& context=*reinterpret_cast<const Context*>(data);
    if(message==WM_INITMENUPOPUP || message==WM_DRAWITEM || message==WM_MEASUREITEM || message==WM_MENUCHAR) {
        LRESULT result=0;
        if(context.third && SUCCEEDED(context.third->HandleMenuMsg2(message,wParam,lParam,&result))) {
            // The shell often returns 0 after filling the struct. Returning that leaves the item
            // with no size, so the menu is invisible. A still-empty row gets a normal menu height.
            if(message==WM_MEASUREITEM) {
                auto* measure=reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
                if(measure && measure->itemHeight==0) {
                    measure->itemHeight=static_cast<UINT>(GetSystemMetrics(SM_CYMENU));
                    if(measure->itemWidth<160) measure->itemWidth=160;
                }
                return TRUE;
            }
            if(message==WM_DRAWITEM) return TRUE;
            return result;
        }
        if(!context.third && context.second && SUCCEEDED(context.second->HandleMenuMsg(message,wParam,lParam))) {
            if(message==WM_MEASUREITEM) {
                auto* measure=reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
                if(measure && measure->itemHeight==0) {
                    measure->itemHeight=static_cast<UINT>(GetSystemMetrics(SM_CYMENU));
                    if(measure->itemWidth<160) measure->itemWidth=160;
                }
                return TRUE;
            }
            return message==WM_DRAWITEM ? TRUE : 0;
        }
    }
    if(message==WM_NCDESTROY) RemoveWindowSubclass(window,Messages,id);
    return DefSubclassProc(window,message,wParam,lParam);
}
}
bool Show(HWND owner,std::vector<std::wstring>& paths,POINT point,bool extended) {
    if (paths.empty()) return false;
    // Shift keeps the classic menu. A normal click uses the menu Windows 11 shows for these
    // items; a path the desktop view cannot select falls through to the classic one.
    if (!extended && desktop::ShowDesktopContextMenu(paths, point)) return true;
    std::vector<PIDLIST_ABSOLUTE> ids;
    for (const auto& path : paths) {
        PIDLIST_ABSOLUTE id = nullptr;
        if (FAILED(SHParseDisplayName(path.c_str(),nullptr,&id,0,nullptr))) {
            for (const auto item : ids) CoTaskMemFree(item);
            return false;
        }
        ids.push_back(id);
    }
    IContextMenu* menu=nullptr;
    IShellFolder* parent = nullptr;
    bool commonParent = true;
    const auto firstParent = ILCloneFull(ids.front());
    if (firstParent) ILRemoveLastID(firstParent);
    else commonParent = false;
    for (std::size_t index=1; index<ids.size() && commonParent; ++index) {
        const auto candidate = ILCloneFull(ids[index]);
        if (candidate) {
            ILRemoveLastID(candidate);
            commonParent = ILIsEqual(firstParent,candidate) != FALSE;
            ILFree(candidate);
        } else commonParent = false;
    }
    if (firstParent) ILFree(firstParent);
    if (commonParent) {
        PCUITEMID_CHILD child = nullptr;
        if (SUCCEEDED(SHBindToParent(ids.front(),IID_PPV_ARGS(&parent),&child))) {
            std::vector<PCUITEMID_CHILD> children;
            for (const auto item : ids) children.push_back(ILFindLastID(item));
            parent->GetUIObjectOf(owner,static_cast<UINT>(children.size()),children.data(),IID_IContextMenu,
                nullptr,reinterpret_cast<void**>(&menu));
        }
    } else if (SUCCEEDED(SHGetDesktopFolder(&parent))) {
        std::vector<PCUITEMID_CHILD> children;
        for (const auto item : ids) children.push_back(reinterpret_cast<PCUITEMID_CHILD>(item));
        parent->GetUIObjectOf(owner,static_cast<UINT>(children.size()),children.data(),IID_IContextMenu,
            nullptr,reinterpret_cast<void**>(&menu));
    }
    if (parent) parent->Release();
    if(!menu) {for (const auto item : ids) CoTaskMemFree(item); return false;}
    HMENU popup=CreatePopupMenu();
    const UINT flags = CMF_NORMAL | CMF_CANRENAME | (extended ? CMF_EXTENDEDVERBS : 0);
    auto result=popup ? menu->QueryContextMenu(popup,0,1,0x6fff,flags):E_OUTOFMEMORY;
    // Shift asks for the extended verbs. On Windows 11 that query can fail after filling nothing
    // usable, while the ordinary query still returns the classic menu.
    if(popup && FAILED(result) && extended) {
        DestroyMenu(popup);
        popup=CreatePopupMenu();
        result=popup ? menu->QueryContextMenu(popup,0,1,0x6fff,CMF_NORMAL | CMF_CANRENAME):E_OUTOFMEMORY;
    }
    Context context;
    menu->QueryInterface(IID_PPV_ARGS(&context.third));
    if(!context.third) menu->QueryInterface(IID_PPV_ARGS(&context.second));
    if(SUCCEEDED(result)) {
        // The fence is a child of the desktop. Windows 11 will not let it become foreground, and
        // TrackPopupMenu then returns without showing anything. A visible top-level window can.
        // The shell paints its items into whichever window owns the menu, so that window has to
        // forward the drawing messages too.
        static bool registered = false;
        if (!registered) {
            WNDCLASSW windowClass{};
            windowClass.lpfnWndProc = DefWindowProcW;
            windowClass.hInstance = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = L"DeskFences.MenuOwner";
            registered = RegisterClassW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }
        // No WS_EX_NOACTIVATE: that style cannot become foreground, and Windows 11 then
        // closes TrackPopupMenu before anything is drawn. The click already belongs to this
        // process, so SetForegroundWindow is allowed; the Alt tap is only the fallback.
        const HWND holder = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"DeskFences.MenuOwner",
            L"", WS_POPUP, point.x, point.y, 1, 1, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        const HWND menuOwner = holder ? holder : owner;
        if (holder) ShowWindow(holder, SW_SHOWNA);
        const HWND foreground = GetForegroundWindow();
        const DWORD foregroundThread = GetWindowThreadProcessId(foreground, nullptr);
        const DWORD current = GetCurrentThreadId();
        const bool attached = foregroundThread && foregroundThread != current &&
            AttachThreadInput(current, foregroundThread, TRUE);
        SetWindowSubclass(menuOwner,Messages,73,reinterpret_cast<DWORD_PTR>(&context));
        SetForegroundWindow(menuOwner);
        if (GetForegroundWindow() != menuOwner) {
            INPUT taps[2]{};
            taps[0].type = INPUT_KEYBOARD;
            taps[0].ki.wVk = VK_MENU;
            taps[1].type = INPUT_KEYBOARD;
            taps[1].ki.wVk = VK_MENU;
            taps[1].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(2, taps, sizeof(INPUT));
            SetForegroundWindow(menuOwner);
        }
        // A right-button release still sitting in the queue is otherwise the click that
        // dismisses the menu, so it never appears. Left button only, after that release.
        MSG pending{};
        while (PeekMessageW(&pending, nullptr, WM_RBUTTONUP, WM_RBUTTONUP, PM_REMOVE)) {}
        while (PeekMessageW(&pending, nullptr, WM_CANCELMODE, WM_CANCELMODE, PM_REMOVE)) {}
        const auto action=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_LEFTALIGN,point.x,point.y,0,menuOwner,nullptr);
        PostMessageW(menuOwner,WM_NULL,0,0);
        if (attached) AttachThreadInput(current, foregroundThread, FALSE);
        RemoveWindowSubclass(menuOwner,Messages,73);
        if (holder) DestroyWindow(holder);
        if(action) {
            wchar_t verb[80]{};
            menu->GetCommandString(action-1,GCS_VERBW,nullptr,reinterpret_cast<LPSTR>(verb),80);
            if(lstrcmpiW(verb,L"rename") == 0 && paths.size() == 1 && !std::wstring_view(paths.front()).starts_with(L"::{")) {
                Rename rename{paths.front(),{}};
                if(ui::ShowDialog(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(720),owner,RenameProc,
                    reinterpret_cast<LPARAM>(&rename)) == IDOK) paths.front()=std::move(rename.result);
            } else {
            CMINVOKECOMMANDINFOEX command{};
            command.cbSize=sizeof(command);
            command.fMask=CMIC_MASK_UNICODE|CMIC_MASK_PTINVOKE;
            command.hwnd=owner;
            command.lpVerb=MAKEINTRESOURCEA(action-1);
            command.lpVerbW=MAKEINTRESOURCEW(action-1);
            command.nShow=SW_SHOWNORMAL;
            command.ptInvoke=point;
            menu->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&command));
            }
        }
    }
    if(context.third) context.third->Release();
    if(context.second) context.second->Release();
    if(popup) DestroyMenu(popup);
    menu->Release();
    for (const auto item : ids) CoTaskMemFree(item);
    return SUCCEEDED(result);
}
bool Show(HWND owner,std::wstring& path,POINT point,bool extended) {
    std::vector<std::wstring> paths{path};
    const bool shown = Show(owner,paths,point,extended);
    path = std::move(paths.front());
    return shown;
}
}
