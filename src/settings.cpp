#include "settings.h"
#include "dialog_style.h"
#include "text_match.h"
#include "ui_theme.h"
#include <shlobj.h>
#include <windowsx.h>
#include <array>
#include <algorithm>
#include <string>

namespace settings {
namespace {
constexpr UINT loadPage = WM_APP + 51;
constexpr UINT_PTR sidebarAnimation=610;
constexpr std::array labels{L"外观",L"分区规则",L"布局与快照",L"插件",L"快捷键",L"桌面页面",L"桌面整理",L"文件显示与引用",L"样式模板",L"界面主题"};
constexpr std::array glyphs{L"\uE790",L"\uE8F1",L"\uE91B",L"\uE74C",L"\uE765",L"\uE7F4",L"\uE8A5",L"\uE8D2",L"\uE8A9",L"\uE790"};
constexpr std::array keywords{
    L"外观 颜色 配色 RGB 图标大小 标题字体 字体 透明度 毛玻璃 圆角 对齐 卷起",
    L"分区规则 扩展名 正则表达式 历史规则 规则名称 重命名",
    L"布局 快照 图片 搜索布局 恢复布局 导出配置",L"插件 便签 搜索插件",L"快捷键 热键 Peek",
    L"桌面页面 显示器 分辨率 页面数量 切换 滚轮 鼠标 拖动",
    L"桌面整理 组合规则 满足条件 发送目标 移动文件 自动整理",L"文件显示 引用字体 实际文件 字体样式 图标染色",
    L"样式模板 保存样式 调用模板 DeskBox 初始样式",L"界面主题 设置配色 深色 浅色 明亮 石墨灰 自定义颜色"};
const themes::Palette& palette=themes::Colors();
int Scale(HWND window,int value) { return MulDiv(value,GetDpiForWindow(window),96); }
void Fill(HDC dc,RECT rect,COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
struct Session {
    Context context;
    int desired = 0;
    bool loading = false;
    bool closing = false;
    bool collapsed = false;
    int sidebarWidth=200;
    int animationStartWidth=200;
    ULONGLONG animationStart=0;
    HFONT heading = nullptr;
    HFONT body = nullptr;
    HFONT icons = nullptr;
};
int CopyConfiguration(const std::filesystem::path& source, const std::filesystem::path& destination) {
    std::error_code error;
    if (std::filesystem::is_regular_file(source, error)) {
        std::filesystem::create_directories(destination.parent_path(), error);
        std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, error);
        return error ? -1 : 1;
    }
    if (!std::filesystem::is_directory(source, error)) return 0;
    int copied = 0;
    for (std::filesystem::recursive_directory_iterator item(source,
            std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && item != end; item.increment(error)) {
        const auto relative = std::filesystem::relative(item->path(), source, error);
        if (error) return -1;
        const auto target = destination / relative;
        if (item->is_regular_file(error)) {
            std::filesystem::create_directories(target.parent_path(), error);
            std::filesystem::copy_file(item->path(), target, std::filesystem::copy_options::overwrite_existing, error);
            if (error) return -1;
            ++copied;
        } else if (!error && item->is_directory(error) && !error) {
            std::filesystem::create_directories(target, error);
            if (error) return -1;
        }
    }
    return error ? -1 : copied;
}
void ExportConfiguration(HWND owner, const std::filesystem::path& layoutFile) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(layoutFile, error)) {
        MessageBoxW(owner, L"当前没有可导出的配置。", L"导出配置", MB_ICONINFORMATION);
        return;
    }
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(owner, L"无法打开文件夹选择窗口。", L"导出配置", MB_ICONWARNING);
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"选择配置导出位置");
    dialog->SetOkButtonLabel(L"导出");
    const auto shown = dialog->Show(owner);
    IShellItem* chosen = nullptr;
    PWSTR selected = nullptr;
    if (SUCCEEDED(shown)) dialog->GetResult(&chosen);
    if (chosen) chosen->GetDisplayName(SIGDN_FILESYSPATH, &selected);
    dialog->Release();
    if (chosen) chosen->Release();
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED) || !selected) {
        CoTaskMemFree(selected);
        return;
    }
    const std::filesystem::path destination(selected);
    CoTaskMemFree(selected);
    const auto stem = layoutFile.stem().native();
    const auto parent = layoutFile.parent_path();
    const std::filesystem::path sources[]{
        layoutFile,
        parent / (stem + L"-pages.bin"),
        parent / (stem + L"-peek.bin"),
        parent / (stem + L"-ui-theme.bin"),
        parent / (stem + L"-rules"),
        parent / (stem + L"-appearance-templates"),
        parent / (stem + L"-organizer"),
        parent / (stem + L"-snapshots"),
        parent / (stem + L"-plugins"),
    };
    int copied = 0;
    bool failed = false;
    for (const auto& source : sources) {
        const auto count = CopyConfiguration(source, destination / source.filename());
        if (count < 0) failed = true;
        else copied += count;
    }
    const auto summary = (failed ? L"部分配置未能导出。已完成 " : L"已导出 ") + std::to_wstring(copied) +
        L" 个文件到：\n" + destination.native() +
        L"\n\n包含布局、围栏外观、分区规则、样式模板、整理方案、桌面页面、快捷键、界面主题、快照和插件配置。不包含围栏中的实际文件。";
    MessageBoxW(owner, summary.c_str(), L"导出配置", failed ? MB_ICONWARNING : MB_ICONINFORMATION);
}
bool CanLeave(HWND window) {
    const auto child = static_cast<HWND>(GetPropW(window, L"DeskFences.SettingsChild"));
    if (!child) return true;
    if (!GetDlgItem(child,241) && !GetDlgItem(child,205)) return true;
    bool modified = false;
    EnumChildWindows(child, [](HWND item, LPARAM context) -> BOOL {
        wchar_t type[16]{};
        GetClassNameW(item, type, 16);
        if (lstrcmpiW(type,L"Edit") == 0 && SendMessageW(item, EM_GETMODIFY, 0, 0))
            *reinterpret_cast<bool*>(context) = true;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&modified));
    return !modified || MessageBoxW(window,L"放弃当前页面尚未应用的修改？",L"围栏设置",
        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES;
}
INT_PTR CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(window,DWLP_USER,lParam);
        SetWindowTextW(window,L"DeskFences 设置");
        auto& session = *reinterpret_cast<Session*>(lParam);
        session.heading = CreateFontW(-Scale(window,28),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        session.body = CreateFontW(-Scale(window,14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        session.icons = CreateFontW(-Scale(window,18),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe MDL2 Assets");
        for (const auto* label : labels)
            SendDlgItemMessageW(window,601,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(window,601,LB_SETCURSEL,0,0);
        SendDlgItemMessageW(window,601,LB_SETITEMHEIGHT,0,Scale(window,48));
        SendDlgItemMessageW(window,602,0x1501,TRUE,reinterpret_cast<LPARAM>(L"搜索设置"));
        SendDlgItemMessageW(window,602,WM_SETFONT,reinterpret_cast<WPARAM>(session.body),TRUE);
        SendDlgItemMessageW(window,609,WM_SETFONT,reinterpret_cast<WPARAM>(session.body),TRUE);
        PostMessageW(window,loadPage,0,0);
        SendMessageW(window,WM_SIZE,0,0);
        return TRUE;
    }
    auto* session=reinterpret_cast<Session*>(GetWindowLongPtrW(window,DWLP_USER));
    if (!session) return FALSE;
    if (message == WM_SIZE) {
        RECT client{};
        GetClientRect(window,&client);
        const int inset=Scale(window,8);
        const int width=Scale(window,session->sidebarWidth);
        const int top=Scale(window,96);
        const int boardMargin=Scale(window,24);
        SetPropW(window,L"DeskFences.SidebarWidth",reinterpret_cast<HANDLE>(static_cast<INT_PTR>(width)));
        MoveWindow(GetDlgItem(window,608),Scale(window,12),Scale(window,58),Scale(window,32),Scale(window,30),TRUE);
        MoveWindow(GetDlgItem(window,601),inset,top,width-inset*2,client.bottom-top-Scale(window,90),TRUE);
        MoveWindow(GetDlgItem(window,607),Scale(window,22),client.bottom-Scale(window,76),width-Scale(window,38),Scale(window,58),TRUE);
        ShowWindow(GetDlgItem(window,607),session->sidebarWidth < 180 ? SW_HIDE : SW_SHOWNA);
        const int exportWidth=Scale(window,96);
        const int exportLeft=client.right-Scale(window,56)-exportWidth;
        const int searchWidth=std::max(100,exportLeft-width-boardMargin-Scale(window,8));
        MoveWindow(GetDlgItem(window,602),width+boardMargin,Scale(window,10),searchWidth,Scale(window,32),TRUE);
        MoveWindow(GetDlgItem(window,609),exportLeft,Scale(window,10),exportWidth,Scale(window,32),TRUE);
        MoveWindow(GetDlgItem(window,604),client.right-Scale(window,48),Scale(window,8),Scale(window,36),Scale(window,32),TRUE);
        // 版面：相对标题下方/侧栏右侧内容区，左右边距=boardMargin，上下边距=boardMargin。
        ui::LayoutPage(window,width+boardMargin,Scale(window,114)+boardMargin);
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE | RDW_ALLCHILDREN);
        return TRUE;
    }
    if (message == WM_TIMER && wParam == sidebarAnimation) {
        const double progress=std::min(1.0,static_cast<double>(GetTickCount64()-session->animationStart)/160.0);
        const double remaining=1.0-progress;
        const double eased=1.0-remaining*remaining*remaining;
        const int target=session->collapsed ? 56 : 200;
        session->sidebarWidth=static_cast<int>(session->animationStartWidth+(target-session->animationStartWidth)*eased+0.5);
        if (progress >= 1.0) KillTimer(window,sidebarAnimation);
        SendMessageW(window,WM_SIZE,0,0);
        return TRUE;
    }
    if (message == WM_GETMINMAXINFO) {
        if (const auto child=static_cast<HWND>(GetPropW(window,L"DeskFences.SettingsChild"))) {
            const auto minimum=reinterpret_cast<INT_PTR>(GetPropW(child,L"DeskFences.PageMinWidth"));
            const auto height=reinterpret_cast<INT_PTR>(GetPropW(child,L"DeskFences.PageHeight"));
            auto& sizes=*reinterpret_cast<MINMAXINFO*>(lParam);
            sizes.ptMinTrackSize.x=static_cast<LONG>(minimum)+Scale(window,248);
            sizes.ptMinTrackSize.y=static_cast<LONG>(height)+Scale(window,114)+Scale(window,48);
            SetWindowLongPtrW(window,DWLP_MSGRESULT,0);
            return TRUE;
        }
    }
    if (message == WM_NCHITTEST) {
        POINT point{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
        ScreenToClient(window,&point);
        if (point.y >= 0 && point.y < Scale(window,52)) {
            SetWindowLongPtrW(window,DWLP_MSGRESULT,HTCAPTION);
            return TRUE;
        }
    }
    if (message == WM_DRAWITEM && wParam == 601) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item.itemID >= labels.size()) return TRUE;
        const auto dc = item.hDC;
        Fill(dc,item.rcItem,palette.sidebar);
        RECT row = item.rcItem;
        InflateRect(&row,-Scale(window,2),-Scale(window,4));
        if (item.itemState & ODS_SELECTED) {
            SelectObject(dc,GetStockObject(DC_BRUSH));
            SelectObject(dc,GetStockObject(NULL_PEN));
            SetDCBrushColor(dc,palette.selection);
            RoundRect(dc,row.left,row.top,row.right,row.bottom,Scale(window,8),Scale(window,8));
            Fill(dc,{row.left,row.top+Scale(window,8),row.left+Scale(window,3),row.bottom-Scale(window,8)},palette.accent);
        }
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,item.itemState & ODS_SELECTED ? palette.accent : palette.muted);
        SelectObject(dc,session->icons);
        RECT icon{row.left+Scale(window,14),row.top,row.left+Scale(window,36),row.bottom};
        DrawTextW(dc,glyphs[item.itemID],-1,&icon,DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc,session->body);
        const int opacity=std::clamp((session->sidebarWidth-56)*255/144,0,255);
        SetTextColor(dc,RGB((GetRValue(palette.ink)*opacity+GetRValue(palette.sidebar)*(255-opacity))/255,
            (GetGValue(palette.ink)*opacity+GetGValue(palette.sidebar)*(255-opacity))/255,
            (GetBValue(palette.ink)*opacity+GetBValue(palette.sidebar)*(255-opacity))/255));
        if (session->sidebarWidth > 96) {
            row.left += Scale(window,52);
            DrawTextW(dc,labels[item.itemID],-1,&row,DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        return TRUE;
    }
    if (message == WM_PAINT || message == WM_PRINTCLIENT) {
        PAINTSTRUCT paint{};
        const auto dc = message == WM_PRINTCLIENT ? reinterpret_cast<HDC>(wParam) : BeginPaint(window,&paint);
        RECT client{};
        GetClientRect(window,&client);
        Fill(dc,client,palette.canvas);
        Fill(dc,{0,0,Scale(window,session->sidebarWidth),client.bottom},palette.sidebar);
        Fill(dc,{0,0,client.right,Scale(window,52)},palette.topbar);
        Fill(dc,{Scale(window,22),Scale(window,20),Scale(window,35),Scale(window,33)},palette.accent);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,palette.ink);
        SelectObject(dc,session->body);
        RECT logo{Scale(window,47),0,Scale(window,session->sidebarWidth-8),Scale(window,52)};
        if (session->sidebarWidth > 96) DrawTextW(dc,L"DeskFences",-1,&logo,DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        SelectObject(dc,session->heading);
        RECT heading{Scale(window,session->sidebarWidth+24),Scale(window,72),client.right-Scale(window,24),Scale(window,114)};
        DrawTextW(dc,labels[session->desired],-1,&heading,DT_SINGLELINE | DT_VCENTER);
        if (message == WM_PAINT) EndPaint(window,&paint);
        return TRUE;
    }
    if (message == loadPage) {
        if (session->loading) return TRUE;
        // A nested modal page can start before DialogBox shows the settings host.
        // Show the host first so the page's modal loop has a visible parent.
        if (!IsWindowVisible(window)) {
            ShowWindow(window,SW_SHOWNORMAL);
            SetForegroundWindow(window);
        }
        session->loading=true;
        while (!session->closing) {
            const int page=session->desired;
            RECT area{};
            GetWindowRect(GetDlgItem(window,601),&area);
            MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&area),2);
            const int boardMargin=Scale(window,24);
            area.left=Scale(window,session->sidebarWidth)+boardMargin;
            area.top=Scale(window,114)+boardMargin;
            ui::EmbedPage(window,area,[&] {session->context.open(page,window);});
            if (!IsWindow(window)) return TRUE;
            if (page == session->desired && !session->closing) {
                PostMessageW(window,loadPage,0,0);
                break;
            }
        }
        session->loading=false;
        if (session->closing) EndDialog(window,0);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == 609) {
        ExportConfiguration(window, session->context.layoutFile);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == 608) {
        session->collapsed = !session->collapsed;
        session->animationStartWidth=session->sidebarWidth;
        session->animationStart=GetTickCount64();
        if (!SetTimer(window,sidebarAnimation,15,nullptr)) {
            session->sidebarWidth=session->collapsed ? 56 : 200;
            SendMessageW(window,WM_SIZE,0,0);
        }
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == 602 && HIWORD(wParam) == EN_CHANGE) {
        wchar_t query[128]{};
        GetDlgItemTextW(window,602,query,128);
        if (!query[0]) return TRUE;
        for (std::size_t index = 0; index < labels.size(); ++index) {
            if (!text::ContainsFolded(keywords[index],query)) continue;
            SendDlgItemMessageW(window,601,LB_SETCURSEL,index,0);
            PostMessageW(window,WM_COMMAND,MAKEWPARAM(601,LBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(window,601)));
            break;
        }
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && (LOWORD(wParam)==IDCANCEL || LOWORD(wParam)==604))) {
        if (!CanLeave(window)) return TRUE;
        session->closing=true;
        if (const auto child=static_cast<HWND>(GetPropW(window,L"DeskFences.SettingsChild"))) EndDialog(child,IDCANCEL);
        else EndDialog(window,0);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam)==601 && HIWORD(wParam)==LBN_SELCHANGE) {
        const auto page=static_cast<int>(SendDlgItemMessageW(window,601,LB_GETCURSEL,0,0));
        if (page == 1 && !session->context.rulesAvailable) {
            SendDlgItemMessageW(window,601,LB_SETCURSEL,session->desired,0);
            MessageBoxW(window,L"文件夹门户显示其目录内容。请从普通围栏进入分区规则。",L"分区规则",MB_OK);
            return TRUE;
        }
        if (page == session->desired) return TRUE;
        if (!CanLeave(window)) {
            SendDlgItemMessageW(window,601,LB_SETCURSEL,session->desired,0);
            return TRUE;
        }
        session->desired=page;
        InvalidateRect(window,nullptr,FALSE);
        if (const auto child=static_cast<HWND>(GetPropW(window,L"DeskFences.SettingsChild"))) EndDialog(child,IDCANCEL);
        else PostMessageW(window,loadPage,0,0);
        return TRUE;
    }
    return FALSE;
}
}
int Open(HINSTANCE instance, HWND owner, Context context) {
    Session session{std::move(context)};
    const auto result = static_cast<int>(ui::ShowDialog(instance,MAKEINTRESOURCEW(600),owner,Proc,reinterpret_cast<LPARAM>(&session)));
    if (session.heading) DeleteObject(session.heading);
    if (session.body) DeleteObject(session.body);
    if (session.icons) DeleteObject(session.icons);
    return result;
}
}
