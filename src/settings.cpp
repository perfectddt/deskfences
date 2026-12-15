#include "settings.h"
#include "dialog_style.h"
#include "storage.h"
#include "text_match.h"
#include "ui_theme.h"
#include <shlobj.h>
#include <windowsx.h>
#include <array>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

namespace settings {
namespace {
constexpr UINT loadPage = WM_APP + 51;
constexpr UINT_PTR sidebarAnimation=610;
constexpr std::array labels{L"外观",L"分区规则",L"布局与快照",L"插件",L"快捷键",L"桌面页面",L"桌面整理",L"文件显示与引用",L"样式模板",L"界面主题"};
constexpr std::array glyphs{L"\uE790",L"\uE8F1",L"\uE91B",L"\uE74C",L"\uE765",L"\uE7F4",L"\uE8A5",L"\uE8D2",L"\uE8A9",L"\uE790"};
constexpr std::array keywords{
    L"外观 颜色 配色 RGB 图标大小 标题字体 字体 透明度 毛玻璃 圆角 对齐 卷起 折叠 收起",
    L"分区规则 扩展名 正则表达式 历史规则 规则名称 重命名",
    L"布局 快照 图片 搜索布局 恢复布局 导出配置 导入配置 分辨率",L"插件 搜索插件 配置位置 插件位置",L"快捷键 热键 Peek 开机启动 登录 自启动",
    L"桌面页面 显示器 分辨率 页面数量 切换 滚轮 鼠标 拖动 对齐摆放 网格",
    L"桌面整理 组合规则 满足条件 发送目标 移动文件 自动整理",L"文件显示 引用字体 实际文件 字体样式 图标染色 缩略图",
    L"样式模板 保存样式 调用模板 DeskBox 初始样式",L"界面主题 设置配色 深色 浅色 明亮 石墨灰 自定义颜色"};
const themes::Palette& palette=themes::Colors();
int Scale(HWND window,int value) { return MulDiv(value,GetDpiForWindow(window),96); }
std::wstring MarkFor(std::wstring_view query) {
    const auto text = std::wstring(text::Trim(query));
    if (text == L"折" || text == L"折叠" || text == L"收" || text == L"收起") return L"卷起";
    return text;
}
void ShowMark(HWND window, const std::wstring& mark) {
    if (const auto child = static_cast<HWND>(GetPropW(window, L"DeskFences.SettingsChild")))
        ui::MarkSearch(child, mark);
}
void Fill(HDC dc,RECT rect,COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
struct Session {
    HINSTANCE instance = nullptr;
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
    // What the open page highlights. "折叠" is not written on the page; the control says "卷起".
    std::wstring mark;
};
struct ArchiveEntry { std::wstring name; std::vector<char> bytes; };
constexpr std::array<std::wstring_view,9> categoryNames{
    L"layout.bin",L"pages.bin",L"peek.bin",L"ui-theme.bin",L"rules/",
    L"appearance-templates/",L"organizer/",L"snapshots/",L"plugins/"};
constexpr std::array<int,9> categoryControls{621,622,623,624,625,626,627,628,629};
bool SafeName(std::wstring_view name) {
    return !name.empty() && name.size() <= 240 && name.front() != L'/' && name.front() != L'\\' &&
        name.find(L':') == name.npos && name.find(L"..") == name.npos &&
        name.find_first_of(L"*?\"<>|") == name.npos;
}
constexpr std::array<bool,9> categoryFolder{false,false,false,false,true,true,true,true,true};
int CategoryOf(std::wstring_view name) {
    for (std::size_t index = 0; index < categoryNames.size(); ++index) {
        if (categoryFolder[index]) {
            if (name.starts_with(categoryNames[index]) && name.size() > categoryNames[index].size()) return static_cast<int>(index);
        } else if (name == categoryNames[index]) return static_cast<int>(index);
    }
    return -1;
}
bool ReadFileBytes(const std::filesystem::path& file, std::vector<char>& bytes) {
    std::ifstream input(file,std::ios::binary);
    if (!input) return false;
    input.seekg(0,std::ios::end);
    const auto size = input.tellg();
    if (size < 0 || size > 32 * 1024 * 1024) return false;
    bytes.resize(static_cast<std::size_t>(size));
    input.seekg(0);
    return bytes.empty() || static_cast<bool>(input.read(bytes.data(),static_cast<std::streamsize>(bytes.size())));
}
void AddConfiguration(std::vector<ArchiveEntry>& entries, const std::filesystem::path& source, const std::wstring& name) {
    std::error_code error;
    if (std::filesystem::is_regular_file(source,error)) {
        ArchiveEntry entry{name,{}};
        if (SafeName(entry.name) && ReadFileBytes(source,entry.bytes)) entries.push_back(std::move(entry));
        return;
    }
    if (!std::filesystem::is_directory(source,error)) return;
    for (std::filesystem::recursive_directory_iterator item(source,std::filesystem::directory_options::skip_permission_denied,error),end;
         !error && item != end; item.increment(error)) {
        if (!item->is_regular_file(error) || error) continue;
        auto relative = std::filesystem::relative(item->path(),source,error).generic_wstring();
        if (error) return;
        ArchiveEntry entry{name + relative,{}};
        if (SafeName(entry.name) && ReadFileBytes(item->path(),entry.bytes)) entries.push_back(std::move(entry));
    }
}
bool WriteArchive(const std::filesystem::path& file, const std::vector<ArchiveEntry>& entries) {
    return storage::WriteAtomically(file,[&](std::ostream& output) {
        output.write("DFCFG",5);
        output.put(1);
        const auto count = static_cast<std::uint32_t>(entries.size());
        output.write(reinterpret_cast<const char*>(&count),sizeof(count));
        for (const auto& entry : entries) {
            const auto chars = static_cast<std::uint16_t>(entry.name.size());
            const auto size = static_cast<std::uint32_t>(entry.bytes.size());
            output.write(reinterpret_cast<const char*>(&chars),sizeof(chars));
            output.write(reinterpret_cast<const char*>(entry.name.data()),chars*sizeof(wchar_t));
            output.write(reinterpret_cast<const char*>(&size),sizeof(size));
            if (size) output.write(entry.bytes.data(),size);
        }
    });
}
bool ReadArchive(const std::filesystem::path& file, std::vector<ArchiveEntry>& entries) {
    std::ifstream input(file,std::ios::binary);
    char magic[5]{};
    char version = 0;
    std::uint32_t count = 0;
    if (!input.read(magic,5) || std::string_view(magic,5) != "DFCFG" || !input.get(version) || version != 1 ||
        !input.read(reinterpret_cast<char*>(&count),sizeof(count)) || count > 10000) return false;
    std::uint64_t total = 0;
    for (std::uint32_t index = 0; index < count; ++index) {
        std::uint16_t chars = 0;
        std::uint32_t size = 0;
        if (!input.read(reinterpret_cast<char*>(&chars),sizeof(chars)) || !chars || chars > 240) return false;
        std::wstring name(chars,L'\0');
        if (!input.read(reinterpret_cast<char*>(name.data()),chars*sizeof(wchar_t))) return false;
        if (!input.read(reinterpret_cast<char*>(&size),sizeof(size)) || size > 32 * 1024 * 1024) return false;
        total += size;
        if (total > 128ull * 1024 * 1024 || !SafeName(name) || CategoryOf(name) < 0) return false;
        ArchiveEntry entry{std::move(name),std::vector<char>(size)};
        if (size && !input.read(entry.bytes.data(),size)) return false;
        entries.push_back(std::move(entry));
    }
    return input.peek() == std::char_traits<char>::eof();
}
struct ImportChoice { std::array<bool,9> available{}; std::array<bool,9> selected{}; bool accepted = false; };
INT_PTR CALLBACK ImportProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog,DWLP_USER,lParam);
        const auto& choice = *reinterpret_cast<ImportChoice*>(lParam);
        for (std::size_t index = 0; index < categoryControls.size(); ++index) {
            EnableWindow(GetDlgItem(dialog,categoryControls[index]),choice.available[index]);
            CheckDlgButton(dialog,categoryControls[index],choice.available[index] ? BST_CHECKED : BST_UNCHECKED);
        }
        SetDlgItemTextW(dialog,630,L"导入后请退出并重新打开 DeskFences。");
        return TRUE;
    }
    auto* choice = reinterpret_cast<ImportChoice*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!choice || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == 631) {
        for (std::size_t index = 0; index < categoryControls.size(); ++index)
            if (choice->available[index]) CheckDlgButton(dialog,categoryControls[index],BST_CHECKED);
        return TRUE;
    }
    if (LOWORD(wParam) == IDOK) {
        bool any = false;
        for (std::size_t index = 0; index < categoryControls.size(); ++index) {
            choice->selected[index] = choice->available[index] && IsDlgButtonChecked(dialog,categoryControls[index]) == BST_CHECKED;
            any = any || choice->selected[index];
        }
        if (!any) { SetDlgItemTextW(dialog,630,L"请至少勾选一项。"); return TRUE; }
        choice->accepted = true;
        EndDialog(dialog,IDOK);
        return TRUE;
    }
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    return FALSE;
}
bool ApplyArchive(const std::filesystem::path& layoutFile, const std::vector<ArchiveEntry>& entries, const ImportChoice& choice) {
    const auto parent = layoutFile.parent_path();
    const auto stem = layoutFile.stem().native();
    const std::filesystem::path folders[]{
        {},{},{},{},
        parent/(stem+L"-rules"),parent/(stem+L"-appearance-templates"),parent/(stem+L"-organizer"),
        parent/(stem+L"-snapshots"),parent/(stem+L"-plugins")};
    std::error_code error;
    for (std::size_t index = 4; index < std::size(folders); ++index)
        if (choice.selected[index]) std::filesystem::remove_all(folders[index],error);
    for (const auto& entry : entries) {
        const auto category = CategoryOf(entry.name);
        if (category < 0 || !choice.selected[category]) continue;
        std::filesystem::path target;
        if (category == 0) target = layoutFile;
        else if (category == 1) target = parent/(stem+L"-pages.bin");
        else if (category == 2) target = parent/(stem+L"-peek.bin");
        else if (category == 3) target = parent/(stem+L"-ui-theme.bin");
        else {
            auto relative = entry.name.substr(categoryNames[category].size());
            std::replace(relative.begin(),relative.end(),L'/',L'\\');
            target = folders[category]/relative;
        }
        if (!storage::WriteAtomically(target,[&](std::ostream& output) {
            if (!entry.bytes.empty()) output.write(entry.bytes.data(),static_cast<std::streamsize>(entry.bytes.size()));
        })) return false;
    }
    return true;
}
void ExportConfiguration(HWND owner, const std::filesystem::path& layoutFile, const std::function<bool()>& flush) {
    if (flush && !flush()) {
        MessageBoxW(owner,L"当前布局尚未写入，导出已取消。",L"导出配置",MB_ICONWARNING);
        return;
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(layoutFile,error)) {
        MessageBoxW(owner,L"当前没有可导出的配置。",L"导出配置",MB_ICONINFORMATION);
        return;
    }
    const auto stem = layoutFile.stem().native();
    const auto parent = layoutFile.parent_path();
    std::vector<ArchiveEntry> entries;
    AddConfiguration(entries,layoutFile,L"layout.bin");
    AddConfiguration(entries,parent/(stem+L"-pages.bin"),L"pages.bin");
    AddConfiguration(entries,parent/(stem+L"-peek.bin"),L"peek.bin");
    AddConfiguration(entries,parent/(stem+L"-ui-theme.bin"),L"ui-theme.bin");
    AddConfiguration(entries,parent/(stem+L"-rules"),L"rules/");
    AddConfiguration(entries,parent/(stem+L"-appearance-templates"),L"appearance-templates/");
    AddConfiguration(entries,parent/(stem+L"-organizer"),L"organizer/");
    AddConfiguration(entries,parent/(stem+L"-snapshots"),L"snapshots/");
    AddConfiguration(entries,parent/(stem+L"-plugins"),L"plugins/");
    if (entries.empty()) {
        MessageBoxW(owner,L"当前没有可导出的配置。",L"导出配置",MB_ICONINFORMATION);
        return;
    }
    IFileSaveDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(owner,L"无法打开保存窗口。",L"导出配置",MB_ICONWARNING);
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
    const COMDLG_FILTERSPEC filter{L"DeskFences 配置",L"*.dfcfg"};
    dialog->SetFileTypes(1,&filter);
    dialog->SetDefaultExtension(L"dfcfg");
    dialog->SetFileName(L"DeskFences.dfcfg");
    dialog->SetTitle(L"导出配置");
    const auto shown = dialog->Show(owner);
    IShellItem* chosen = nullptr;
    PWSTR selected = nullptr;
    if (SUCCEEDED(shown)) dialog->GetResult(&chosen);
    if (chosen) chosen->GetDisplayName(SIGDN_FILESYSPATH,&selected);
    dialog->Release();
    if (chosen) chosen->Release();
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED) || !selected) { CoTaskMemFree(selected); return; }
    const std::filesystem::path destination(selected);
    CoTaskMemFree(selected);
    if (!WriteArchive(destination,entries))
        MessageBoxW(owner,L"配置文件写入失败，请检查目标位置是否可写。",L"导出配置",MB_ICONWARNING);
    else MessageBoxW(owner,(L"配置已导出为一个文件：\n"+destination.native()+
        L"\n\n包含当前布局、已记住的各分辨率布局、布局快照和预览图，以及围栏外观、分区规则、样式模板、整理方案、桌面页面、快捷键、界面主题和插件配置。不包含围栏中的实际文件。").c_str(),
        L"导出配置",MB_ICONINFORMATION);
}
void ImportConfiguration(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(owner,L"无法打开文件选择窗口。",L"导入配置",MB_ICONWARNING);
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    const COMDLG_FILTERSPEC filter{L"DeskFences 配置",L"*.dfcfg"};
    dialog->SetFileTypes(1,&filter);
    dialog->SetTitle(L"选择要导入的配置文件");
    const auto shown = dialog->Show(owner);
    IShellItem* chosen = nullptr;
    PWSTR selected = nullptr;
    if (SUCCEEDED(shown)) dialog->GetResult(&chosen);
    if (chosen) chosen->GetDisplayName(SIGDN_FILESYSPATH,&selected);
    dialog->Release();
    if (chosen) chosen->Release();
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED) || !selected) { CoTaskMemFree(selected); return; }
    const std::filesystem::path source(selected);
    CoTaskMemFree(selected);
    std::vector<ArchiveEntry> entries;
    if (!ReadArchive(source,entries)) {
        MessageBoxW(owner,L"这个文件不是可用的 DeskFences 配置。",L"导入配置",MB_ICONWARNING);
        return;
    }
    ImportChoice choice;
    for (const auto& entry : entries) {
        const auto category = CategoryOf(entry.name);
        if (category >= 0) choice.available[category] = true;
    }
    ui::ShowDialog(instance,MAKEINTRESOURCEW(620),owner,ImportProc,reinterpret_cast<LPARAM>(&choice));
    if (!choice.accepted) return;
    if (!ApplyArchive(layoutFile,entries,choice))
        MessageBoxW(owner,L"部分配置未能导入，请检查数据目录后重试。",L"导入配置",MB_ICONWARNING);
    else MessageBoxW(owner,L"所选配置已导入。请退出并重新打开 DeskFences 后生效。",L"导入配置",MB_ICONINFORMATION);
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
        SetPropW(window, L"DeskFences.SearchMark", &session.mark);
        SendDlgItemMessageW(window,602,WM_SETFONT,reinterpret_cast<WPARAM>(session.body),TRUE);
        SendDlgItemMessageW(window,609,WM_SETFONT,reinterpret_cast<WPARAM>(session.body),TRUE);
        SendDlgItemMessageW(window,611,WM_SETFONT,reinterpret_cast<WPARAM>(session.body),TRUE);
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
        const int buttonWidth=Scale(window,96);
        const int exportLeft=client.right-Scale(window,56)-buttonWidth;
        const int importLeft=exportLeft-Scale(window,8)-buttonWidth;
        const int searchWidth=std::max(100,importLeft-width-boardMargin-Scale(window,8));
        MoveWindow(GetDlgItem(window,602),width+boardMargin,Scale(window,10),searchWidth,Scale(window,32),TRUE);
        MoveWindow(GetDlgItem(window,611),importLeft,Scale(window,10),buttonWidth,Scale(window,32),TRUE);
        MoveWindow(GetDlgItem(window,609),exportLeft,Scale(window,10),buttonWidth,Scale(window,32),TRUE);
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
        // The whole top bar is the caption so the borderless window can be dragged. The search
        // box and the buttons sit in that band; treating them as caption swallows every click,
        // so the search box never gets focus and never receives what is typed.
        const HWND under = ChildWindowFromPointEx(window, point, CWP_SKIPINVISIBLE);
        if (under && under != window) return FALSE;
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
        while (!session->closing && !ui::DialogsClosing()) {
            const int page=session->desired;
            RECT area{};
            GetWindowRect(GetDlgItem(window,601),&area);
            MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&area),2);
            const int boardMargin=Scale(window,24);
            area.left=Scale(window,session->sidebarWidth)+boardMargin;
            area.top=Scale(window,114)+boardMargin;
            ui::EmbedPage(window,area,[&] {session->context.open(page,window);});
            if (!IsWindow(window) || ui::DialogsClosing()) return TRUE;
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
        ExportConfiguration(window, session->context.layoutFile, session->context.flush);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == 611) {
        ImportConfiguration(session->instance, window, session->context.layoutFile);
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
        const auto raw = std::wstring(text::Trim(query));
        session->mark = MarkFor(raw);
        ShowMark(window, session->mark);
        if (raw.empty()) return TRUE;
        for (std::size_t index = 0; index < labels.size(); ++index) {
            if (!text::ContainsFolded(keywords[index], raw) && !text::ContainsFolded(labels[index], raw)) continue;
            if (static_cast<int>(index) == session->desired) break;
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
    Session session{instance, std::move(context)};
    const auto result = static_cast<int>(ui::ShowDialog(instance,MAKEINTRESOURCEW(600),owner,Proc,reinterpret_cast<LPARAM>(&session)));
    if (session.heading) DeleteObject(session.heading);
    if (session.body) DeleteObject(session.body);
    if (session.icons) DeleteObject(session.icons);
    return result;
}
}
