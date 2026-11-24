#include "desktop_pages.h"
#include "dialog_style.h"
#include "storage.h"
#include "layout.h"
#include <array>
#include <algorithm>

namespace pages {
namespace {
std::filesystem::path File(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-pages.bin");
}
constexpr std::array<int, 5> controls{702,703,704,706,707};
std::array<bool*, 5> Fields(Options& options) {
    return {&options.enabled,&options.keyboard,&options.wheel,&options.chordDrag,&options.reveal};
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
        Refresh(dialog,editor);
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!editor) return FALSE;
    if (message == WM_NCDESTROY) editor->dialog = nullptr;
    if (message == WM_COMMAND) {
        const auto command = LOWORD(wParam);
        if (command == 715 && editor->dissolve) { editor->dissolve(); return TRUE; }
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
         record[0] != 0x34504744 && record[0] != 0x35504744 && record[0] != 0x36504744)) return {};
    Options options;
    for (std::size_t index = 1; index < record.size(); ++index) {
        unsigned limit = 1;
        if (index == 5 && record[0] == 0x35504744) limit = 7;
        if (index == 5 && record[0] == 0x36504744) limit = 15;
        if (record[index] > limit) return {};
    }
    options.enabled = record[1];
    options.keyboard = record[2];
    options.wheel = record[3];
    options.chordDrag = record[0] == 0x31504744 || record[0] == 0x32504744 || record[4] != 0;
    options.reveal = record[6];
    const bool current = record[0] == 0x35504744 || record[0] == 0x36504744;
    options.fencesHidden = current && (record[5] & 1) != 0;
    options.desktopMode = !current || (record[5] & 2) != 0;
    options.pinned = current && (record[5] & 4) != 0;
    options.snap = record[0] != 0x36504744 || (record[5] & 8) != 0;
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
    if (record[0] == 0x34504744 || record[0] == 0x35504744) {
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
    return input.peek() == std::char_traits<char>::eof() ? options : Options{};
}
bool Save(const std::filesystem::path& layoutFile, const Options& options) {
    if (layoutFile.empty()) return false;
    return storage::WriteAtomically(File(layoutFile),[&](std::ostream& output) {
        const unsigned view = (options.fencesHidden ? 1u : 0u) | (options.desktopMode ? 2u : 0u) |
            (options.pinned ? 4u : 0u) | (options.snap ? 8u : 0u);
        const std::array<unsigned,7> record{0x36504744,options.enabled,options.keyboard,options.wheel,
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
}
