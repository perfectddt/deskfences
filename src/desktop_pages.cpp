#include "desktop_pages.h"
#include "dialog_style.h"
#include "storage.h"
#include "layout.h"
#include <array>
#include <algorithm>
#include <string>

namespace pages {
namespace {
std::filesystem::path File(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-pages.bin");
}
constexpr std::array<int, 6> controls{702,703,704,706,707,725};
std::array<bool*, 6> Fields(Options& options) {
    return {&options.enabled,&options.keyboard,&options.wheel,&options.chordDrag,&options.reveal,&options.iconAlign};
}
void Refresh(HWND dialog, Editor& editor) {
    const auto index = SendDlgItemMessageW(dialog,708,CB_GETCURSEL,0,0);
    if (index < 0 || static_cast<std::size_t>(index) >= editor.displays.size()) return;
    const auto monitor = editor.displays[index].monitor;
    SendDlgItemMessageW(dialog,709,CB_RESETCONTENT,0,0);
    const auto count = editor.count ? editor.count(monitor) : 4;
    for (unsigned page = 0; page < count; ++page) {
        const auto name = L"第 " + std::to_wstring(page + 1) + L" 页";
        SendDlgItemMessageW(dialog,709,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
    }
    SetDlgItemInt(dialog,713,count,FALSE);
    SendDlgItemMessageW(dialog,709,CB_SETCURSEL,editor.current(monitor),0);
}
INT_PTR CALLBACK Proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<Editor*>(lParam);
        editor.dialog = dialog;
        SetWindowLongPtrW(dialog,DWLP_USER,lParam);
        const auto fields = Fields(editor.options);
        for (std::size_t index = 0; index < controls.size(); ++index)
            CheckDlgButton(dialog,controls[index],*fields[index] ? BST_CHECKED : BST_UNCHECKED);
        for (const auto& display : editor.displays)
            SendDlgItemMessageW(dialog,708,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(display.name.c_str()));
        SendDlgItemMessageW(dialog,708,CB_SETCURSEL,editor.selected,0);
        SetDlgItemTextW(dialog,712,editor.status.c_str());
        CheckDlgButton(dialog,722,editor.options.showIndex ? BST_CHECKED : BST_UNCHECKED);
        constexpr const wchar_t* places[]{
            L"左上角", L"顶部居中", L"右上角",
            L"左侧居中", L"正中", L"右侧居中",
            L"左下角", L"底部居中", L"右下角", L"自定义"};
        for (const auto* place : places)
            SendDlgItemMessageW(dialog,723,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(place));
        SendDlgItemMessageW(dialog,723,CB_SETCURSEL,std::min(editor.options.indexAnchor,9u),0);
        Refresh(dialog,editor);
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!editor) return FALSE;
    if (message == WM_NCDESTROY) editor->dialog = nullptr;
    if (message == WM_COMMAND) {
        const auto command = LOWORD(wParam);
        if (command == 715 && editor->dissolve) { editor->dissolve(); return TRUE; }
        if (command == 722 || (command == 723 && HIWORD(wParam) == CBN_SELCHANGE)) {
            Options choice = editor->options;
            choice.showIndex = IsDlgButtonChecked(dialog,722) == BST_CHECKED;
            if (command == 723) {
                const auto place = SendDlgItemMessageW(dialog,723,CB_GETCURSEL,0,0);
                if (place >= 0 && place <= 9) choice.indexAnchor = static_cast<unsigned>(place);
            }
            if (Save(editor->layoutFile,choice)) {
                editor->options = choice;
                if (editor->changed) editor->changed();
                const auto display = SendDlgItemMessageW(dialog,708,CB_GETCURSEL,0,0);
                if (display >= 0 && static_cast<std::size_t>(display) < editor->displays.size() && editor->current) {
                    const auto monitor = editor->displays[display].monitor;
                    const auto page = editor->current(monitor);
                    const auto total = editor->count ? editor->count(monitor) : 4u;
                    ShowIndicator(reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(dialog,GWLP_HINSTANCE)),
                        monitor,page,total,editor->options,editor->layoutFile,{},dialog);
                }
                SetDlgItemTextW(dialog,712,choice.showIndex ? L"页码位置已保存。切换页面时会显示。"
                    : L"已关闭页码提示。");
            } else {
                CheckDlgButton(dialog,722,editor->options.showIndex ? BST_CHECKED : BST_UNCHECKED);
                SendDlgItemMessageW(dialog,723,CB_SETCURSEL,std::min(editor->options.indexAnchor,9u),0);
                SetDlgItemTextW(dialog,712,L"无法保存设置，请检查数据目录。");
            }
            return TRUE;
        }
        if (command == 724) {
            const auto display = SendDlgItemMessageW(dialog,708,CB_GETCURSEL,0,0);
            const auto page = SendDlgItemMessageW(dialog,709,CB_GETCURSEL,0,0);
            if (display < 0 || static_cast<std::size_t>(display) >= editor->displays.size() || page < 0 ||
                !editor->moveIcons) return TRUE;
            SetDlgItemTextW(dialog,712,editor->moveIcons(
                editor->displays[display].monitor,static_cast<unsigned>(page)).c_str());
            Refresh(dialog,*editor);
            return TRUE;
        }
        if (command == 714) {
            const auto display = SendDlgItemMessageW(dialog,708,CB_GETCURSEL,0,0);
            const auto count = GetDlgItemInt(dialog,713,nullptr,FALSE);
            if (display < 0 || static_cast<std::size_t>(display) >= editor->displays.size()) return TRUE;
            if (count < 1 || count > layout::pageCount) {
                SetDlgItemTextW(dialog,712,L"每屏页面数量可设置为 1–64。");
            } else if (editor->resize && editor->resize(editor->displays[display].monitor,count)) {
                Refresh(dialog,*editor);
                SetDlgItemTextW(dialog,712,L"页面数量已保存。超出数量的围栏已归入最后一页。");
            } else SetDlgItemTextW(dialog,712,L"无法保存页面数量。");
            return TRUE;
        }
        if (std::find(controls.begin(),controls.end(),command) != controls.end()) {
            Options choice = editor->options;
            const auto fields = Fields(choice);
            for (std::size_t index = 0; index < controls.size(); ++index)
                *fields[index] = IsDlgButtonChecked(dialog,controls[index]) == BST_CHECKED;
            if (Save(editor->layoutFile,choice)) {
                editor->options = choice;
                editor->changed();
                SetDlgItemTextW(dialog,712,L"设置已保存。");
            } else {
                const auto previous = Fields(editor->options);
                for (std::size_t index = 0; index < controls.size(); ++index)
                    CheckDlgButton(dialog,controls[index],*previous[index] ? BST_CHECKED : BST_UNCHECKED);
                SetDlgItemTextW(dialog,712,L"无法保存设置，请检查数据目录。");
            }
            return TRUE;
        }
        if (command == 708 && HIWORD(wParam) == CBN_SELCHANGE) { Refresh(dialog,*editor); return TRUE; }
        if ((command == 709 && HIWORD(wParam) == CBN_SELCHANGE) || command == 710 || command == 711) {
            const auto display = SendDlgItemMessageW(dialog,708,CB_GETCURSEL,0,0);
            const auto page = SendDlgItemMessageW(dialog,709,CB_GETCURSEL,0,0);
            if (display < 0 || static_cast<std::size_t>(display) >= editor->displays.size() || page < 0) return TRUE;
            if (!editor->options.enabled) {
                SetDlgItemTextW(dialog,712,L"请先启用桌面页面。");
                return TRUE;
            }
            const auto monitor = editor->displays[display].monitor;
            if (command == 710) editor->move(monitor,static_cast<unsigned>(page));
            else if (command == 711) editor->create(monitor,static_cast<unsigned>(page));
            else editor->select(monitor,static_cast<unsigned>(page));
            Refresh(dialog,*editor);
            return TRUE;
        }
        if (command == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    }
    return FALSE;
}
}
Options Load(const std::filesystem::path& layoutFile) {
    std::array<unsigned,7> record{};
    std::ifstream input(File(layoutFile),std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(record.data()),sizeof(record)) ||
        (record[0] != 0x31504744 && record[0] != 0x32504744 && record[0] != 0x33504744 &&
         record[0] != 0x34504744 && record[0] != 0x35504744 && record[0] != 0x36504744 &&
         record[0] != 0x37504744 && record[0] != 0x38504744)) return {};
    Options options;
    for (std::size_t index = 1; index < record.size(); ++index) {
        unsigned limit = 1;
        if (index == 5 && record[0] == 0x35504744) limit = 7;
        if (index == 5 && (record[0] == 0x36504744 || record[0] == 0x37504744 || record[0] == 0x38504744)) limit = 15;
        if (record[index] > limit) return {};
    }
    options.enabled = record[1];
    options.keyboard = record[2];
    options.wheel = record[3];
    options.chordDrag = record[0] == 0x31504744 || record[0] == 0x32504744 || record[4] != 0;
    options.reveal = record[6];
    const bool current = record[0] == 0x35504744 || record[0] == 0x36504744 ||
        record[0] == 0x37504744 || record[0] == 0x38504744;
    options.fencesHidden = current && (record[5] & 1) != 0;
    options.desktopMode = !current || (record[5] & 2) != 0;
    options.pinned = current && (record[5] & 4) != 0;
    options.snap = (record[0] != 0x36504744 && record[0] != 0x37504744 && record[0] != 0x38504744) ||
        (record[5] & 8) != 0;
    if (record[0] != 0x31504744) {
        unsigned count = 0;
        if (!input.read(reinterpret_cast<char*>(&count),sizeof(count)) || count > 128) return {};
        for (unsigned index = 0; index < count; ++index) {
            std::uint64_t display = 0;
            unsigned pages = 0;
            if (!input.read(reinterpret_cast<char*>(&display),sizeof(display)) ||
                !input.read(reinterpret_cast<char*>(&pages),sizeof(pages)) || !display ||
                pages < 1 || pages > layout::pageCount) return {};
            options.counts[display] = pages;
        }
    }
    if (record[0] == 0x34504744 || record[0] == 0x35504744 || record[0] == 0x36504744 ||
        record[0] == 0x37504744 || record[0] == 0x38504744) {
        unsigned activeCount = 0;
        if (!input.read(reinterpret_cast<char*>(&activeCount),sizeof(activeCount)) || activeCount > 128) return {};
        for (unsigned index = 0; index < activeCount; ++index) {
            std::uint64_t display = 0;
            unsigned page = 0;
            if (!input.read(reinterpret_cast<char*>(&display),sizeof(display)) ||
                !input.read(reinterpret_cast<char*>(&page),sizeof(page)) || !display ||
                page >= layout::pageCount) return {};
            options.active[display] = page;
        }
    }
    if (record[0] == 0x37504744 || record[0] == 0x38504744) {
        unsigned show = 0, anchor = 0, x = 0, y = 0;
        if (!input.read(reinterpret_cast<char*>(&show),sizeof(show)) ||
            !input.read(reinterpret_cast<char*>(&anchor),sizeof(anchor)) ||
            !input.read(reinterpret_cast<char*>(&x),sizeof(x)) ||
            !input.read(reinterpret_cast<char*>(&y),sizeof(y)) ||
            show > 1 || anchor > 9 || x > 1000 || y > 1000) return {};
        options.showIndex = show;
        options.indexAnchor = anchor;
        options.indexX = x;
        options.indexY = y;
        if (record[0] == 0x38504744) {
            unsigned align = 0;
            if (!input.read(reinterpret_cast<char*>(&align),sizeof(align)) || align > 1) return {};
            options.iconAlign = align != 0;
        }
    }
    return input.peek() == std::char_traits<char>::eof() ? options : Options{};
}
bool Save(const std::filesystem::path& layoutFile, const Options& options) {
    if (layoutFile.empty()) return false;
    return storage::WriteAtomically(File(layoutFile),[&](std::ostream& output) {
        const unsigned view = (options.fencesHidden ? 1u : 0u) | (options.desktopMode ? 2u : 0u) |
            (options.pinned ? 4u : 0u) | (options.snap ? 8u : 0u);
        const std::array<unsigned,7> record{0x38504744,options.enabled,options.keyboard,options.wheel,
            options.chordDrag,view,options.reveal};
        output.write(reinterpret_cast<const char*>(record.data()),sizeof(record));
        const unsigned count = static_cast<unsigned>(options.counts.size());
        output.write(reinterpret_cast<const char*>(&count),sizeof(count));
        for (const auto& [display,pages] : options.counts) {
            output.write(reinterpret_cast<const char*>(&display),sizeof(display));
            output.write(reinterpret_cast<const char*>(&pages),sizeof(pages));
        }
        const unsigned activeCount = static_cast<unsigned>(options.active.size());
        output.write(reinterpret_cast<const char*>(&activeCount),sizeof(activeCount));
        for (const auto& [display,page] : options.active) {
            output.write(reinterpret_cast<const char*>(&display),sizeof(display));
            output.write(reinterpret_cast<const char*>(&page),sizeof(page));
        }
        const unsigned anchor = std::min(options.indexAnchor,9u);
        const unsigned x = std::min(options.indexX,1000u);
        const unsigned y = std::min(options.indexY,1000u);
        const unsigned show = options.showIndex ? 1u : 0u;
        output.write(reinterpret_cast<const char*>(&show),sizeof(show));
        output.write(reinterpret_cast<const char*>(&anchor),sizeof(anchor));
        output.write(reinterpret_cast<const char*>(&x),sizeof(x));
        output.write(reinterpret_cast<const char*>(&y),sizeof(y));
        const unsigned align = options.iconAlign ? 1u : 0u;
        output.write(reinterpret_cast<const char*>(&align),sizeof(align));
    });
}
void SyncCurrentPage(Editor& editor, HMONITOR monitor) {
    if (!editor.dialog) return;
    const auto selected = SendDlgItemMessageW(editor.dialog,708,CB_GETCURSEL,0,0);
    if (selected < 0 || static_cast<std::size_t>(selected) >= editor.displays.size() ||
        editor.displays[selected].monitor != monitor) return;
    SendDlgItemMessageW(editor.dialog,709,CB_SETCURSEL,editor.current(monitor),0);
}

void Open(HINSTANCE instance, HWND owner, Editor& editor) {
    ui::ShowDialog(instance,MAKEINTRESOURCEW(700),owner,Proc,reinterpret_cast<LPARAM>(&editor));
}

RECT PlaceIndicator(const RECT& work, SIZE size, unsigned anchor, unsigned xPermille, unsigned yPermille) {
    const LONG width = std::max(work.right - work.left,size.cx);
    const LONG height = std::max(work.bottom - work.top,size.cy);
    const LONG margin = 24;
    LONG left = work.left + margin;
    LONG top = work.top + margin;
    const auto column = anchor % 3;
    const auto row = anchor / 3;
    if (anchor >= 9) {
        left = work.left + (width - size.cx) * static_cast<LONG>(std::min(xPermille,1000u)) / 1000;
        top = work.top + (height - size.cy) * static_cast<LONG>(std::min(yPermille,1000u)) / 1000;
    } else {
        if (column == 1) left = work.left + (width - size.cx) / 2;
        else if (column == 2) left = work.right - size.cx - margin;
        if (row == 1) top = work.top + (height - size.cy) / 2;
        else if (row == 2) top = work.bottom - size.cy - margin;
    }
    left = std::clamp(left,work.left,work.right - size.cx);
    top = std::clamp(top,work.top,work.bottom - size.cy);
    return {left,top,left + size.cx,top + size.cy};
}

namespace {
constexpr wchar_t indicatorClass[] = L"DeskFences.PageIndicator";
constexpr UINT_PTR hideTimer = 1;
struct Indicator {
    Options* options = nullptr;
    std::filesystem::path layoutFile;
    std::wstring text;
    HMONITOR monitor = nullptr;
    HWND anchorList = nullptr;
    bool dragging = false;
    POINT dragOffset{};
};
void HideIndicator() {
    if (const HWND window = FindWindowW(indicatorClass, nullptr)) ShowWindow(window, SW_HIDE);
}
Indicator* Current(HWND window) {
    return reinterpret_cast<Indicator*>(GetWindowLongPtrW(window,GWLP_USERDATA));
}
LRESULT CALLBACK IndicatorProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* created = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(created->lpCreateParams));
    }
    auto* state = Current(window);
    if (message == WM_PAINT && state) {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window,&paint);
        RECT area{};
        GetClientRect(window,&area);
        HBRUSH fill = CreateSolidBrush(RGB(18,22,30));
        HBRUSH edge = CreateSolidBrush(RGB(90,150,220));
        FillRect(dc,&area,fill);
        FrameRect(dc,&area,edge);
        DeleteObject(fill);
        DeleteObject(edge);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(236,240,246));
        SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
        DrawTextW(dc,state->text.c_str(),-1,&area,DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(window,&paint);
        return 0;
    }
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_LBUTTONDOWN && state) {
        KillTimer(window, hideTimer);
        SetCapture(window);
        state->dragging = true;
        RECT bounds{};
        GetWindowRect(window,&bounds);
        POINT cursor{};
        GetCursorPos(&cursor);
        state->dragOffset = {cursor.x - bounds.left,cursor.y - bounds.top};
        return 0;
    }
    if (message == WM_MOUSEMOVE && state && state->dragging) {
        POINT cursor{};
        GetCursorPos(&cursor);
        SetWindowPos(window,HWND_TOPMOST,cursor.x - state->dragOffset.x,cursor.y - state->dragOffset.y,
            0,0,SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
    }
    if ((message == WM_LBUTTONUP || message == WM_CAPTURECHANGED) && state && state->dragging) {
        state->dragging = false;
        if (message == WM_LBUTTONUP) ReleaseCapture();
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (state->options && state->monitor && GetMonitorInfoW(state->monitor,&info)) {
            RECT bounds{};
            GetWindowRect(window,&bounds);
            const auto& work = info.rcWork;
            const LONG spanX = std::max(1L,work.right - work.left - (bounds.right - bounds.left));
            const LONG spanY = std::max(1L,work.bottom - work.top - (bounds.bottom - bounds.top));
            state->options->indexAnchor = 9;
            state->options->indexX = static_cast<unsigned>(std::clamp(
                (bounds.left - work.left) * 1000 / spanX,0L,1000L));
            state->options->indexY = static_cast<unsigned>(std::clamp(
                (bounds.top - work.top) * 1000 / spanY,0L,1000L));
            if (!state->layoutFile.empty()) Save(state->layoutFile,*state->options);
            if (state->anchorList && IsWindow(state->anchorList))
                SendDlgItemMessageW(state->anchorList,723,CB_SETCURSEL,9,0);
        }
        SetTimer(window,hideTimer,1600,nullptr);
        return 0;
    }
    if (message == WM_TIMER && wParam == hideTimer) {
        KillTimer(window,hideTimer);
        ShowWindow(window,SW_HIDE);
        return 0;
    }
    if (message == WM_NCHITTEST) return HTCLIENT;
    return DefWindowProcW(window,message,wParam,lParam);
}
HWND IndicatorWindow(HINSTANCE instance, Indicator& state) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW window{};
        window.lpfnWndProc = IndicatorProc;
        window.hInstance = instance;
        window.hCursor = LoadCursorW(nullptr,IDC_SIZEALL);
        window.lpszClassName = indicatorClass;
        registered = RegisterClassW(&window) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }
    static HWND window = nullptr;
    static Indicator* stored = nullptr;
    if (!window || !IsWindow(window) || stored != &state) {
        if (window && IsWindow(window)) DestroyWindow(window);
        stored = &state;
        window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,indicatorClass,L"",
            WS_POPUP,0,0,0,0,nullptr,nullptr,instance,&state);
    }
    return window;
}
}

void ShowIndicator(HINSTANCE instance, HMONITOR monitor, unsigned page, unsigned total,
    Options& options, const std::filesystem::path& layoutFile, std::wstring text, HWND anchorList) {
    if (!options.showIndex || !options.enabled || !monitor) {
        HideIndicator();
        return;
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor,&info)) return;
    static Indicator state;
    state.options = &options;
    state.layoutFile = layoutFile;
    state.monitor = monitor;
    state.anchorList = anchorList;
    state.text = text.empty() ? L"第 " + std::to_wstring(page + 1) + L" / " + std::to_wstring(total) + L" 页"
        : std::move(text);
    const HWND window = IndicatorWindow(instance,state);
    if (!window) return;
    const HDC screen = GetDC(nullptr);
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    const auto previous = SelectObject(screen,font);
    SIZE measured{};
    GetTextExtentPoint32W(screen,state.text.c_str(),static_cast<int>(state.text.size()),&measured);
    SelectObject(screen,previous);
    ReleaseDC(nullptr,screen);
    if (measured.cx <= 0) measured.cx = 96;
    if (measured.cy <= 0) measured.cy = 16;
    const SIZE size{std::max(measured.cx + 48,140L),std::max(measured.cy + 28,44L)};
    const RECT place = PlaceIndicator(info.rcWork,size,options.indexAnchor,options.indexX,options.indexY);
    SetWindowPos(window,HWND_TOPMOST,place.left,place.top,place.right - place.left,place.bottom - place.top,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(window,nullptr,TRUE);
    SetTimer(window,hideTimer,1600,nullptr);
}
}
