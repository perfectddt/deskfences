#include "dialog_style.h"
#include "plugins.h"
#include "desktop_picker.h"
#include "org_tasks.h"
#include "plugin_store.h"
#include "plugins_ids.h"
#include "text_match.h"
#include "todo_tasks.h"
#include "ui_theme.h"

#include <shlobj.h>
#include <shellapi.h>
#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace plugins {
namespace {
struct Manager {
    HINSTANCE instance;
    Store store;
    std::filesystem::path layoutFile;
    std::vector<Package> packages;
    SearchSource searchSource;
};

struct Panel {
    const Store& store;
    const Package& package;
    const std::wstring& text;
};

struct SearchPanel {
    const SearchSource& source;
    SearchResults results;
};

using Note = todo::Item;
using NoteView = todo::View;

struct NotesPanel {
    const Store& store;
    const Package& package;
    std::vector<Note> notes;
    std::vector<std::size_t> visible;
    NoteView view = NoteView::All;
    bool dirty = false;
    bool org = false;
    std::filesystem::path folder;
    std::wstring filter;
};

constexpr std::array noteColors{
    RGB(232, 84, 84), RGB(232, 168, 56), RGB(232, 208, 64), RGB(92, 184, 92),
    RGB(56, 168, 196), RGB(92, 124, 232), RGB(156, 108, 220), RGB(92, 196, 156), RGB(220, 108, 156)};

const SearchResult* SelectedResult(HWND dialog, const SearchPanel& panel) {
    const auto index = SendDlgItemMessageW(dialog, IDC_SEARCH_RESULTS, LB_GETCURSEL, 0, 0);
    return index >= 0 && static_cast<std::size_t>(index) < panel.results.items.size()
        ? &panel.results.items[index] : nullptr;
}

void UpdateSearchSelection(HWND dialog, const SearchPanel& panel) {
    const auto* result = SelectedResult(dialog, panel);
    SetDlgItemTextW(dialog, IDC_SEARCH_PATH, result ? result->path.c_str() : L"");
    EnableWindow(GetDlgItem(dialog, IDC_SEARCH_OPEN), result != nullptr);
}

void RunSearch(HWND dialog, SearchPanel& panel) {
    std::array<wchar_t, maxSearchQuery + 1> buffer{};
    const int length = GetDlgItemTextW(dialog, IDC_SEARCH_QUERY, buffer.data(), static_cast<int>(buffer.size()));
    const auto query = text::Trim(std::wstring_view(buffer.data(), length));
    SendDlgItemMessageW(dialog, IDC_SEARCH_RESULTS, LB_RESETCONTENT, 0, 0);
    panel.results = FindFenceItems(panel.source, query);
    const auto count = panel.results.items.size();
    std::wstring status;
    if (query.empty()) {
        status = L"请输入关键词。";
    } else if (count == 0) {
        status = L"未找到匹配的项目。";
    } else {
        for (const auto& result : panel.results.items) {
            const auto label = result.name + L"  ·  " + result.fence;
            SendDlgItemMessageW(dialog, IDC_SEARCH_RESULTS, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        SendDlgItemMessageW(dialog, IDC_SEARCH_RESULTS, LB_SETCURSEL, 0, 0);
        status = panel.results.limited ? L"仅显示前 " + std::to_wstring(count) + L" 项，请缩小搜索范围。"
                                       : L"找到 " + std::to_wstring(count) + L" 个项目。";
    }
    UpdateSearchSelection(dialog, panel);
    SetDlgItemTextW(dialog, IDC_SEARCH_STATUS, status.c_str());
}

INT_PTR CALLBACK SearchProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        SendDlgItemMessageW(dialog, IDC_SEARCH_QUERY, EM_SETLIMITTEXT, maxSearchQuery, 0);
        return TRUE;
    }
    auto* panel = reinterpret_cast<SearchPanel*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!panel || message != WM_COMMAND) return FALSE;
    const auto command = LOWORD(wParam);
    const auto notification = HIWORD(wParam);
    if (command == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
    } else if (command == IDOK) {
        RunSearch(dialog, *panel);
    } else if (command == IDC_SEARCH_QUERY && notification == EN_CHANGE) {
        panel->results = {};
        SendDlgItemMessageW(dialog, IDC_SEARCH_RESULTS, LB_RESETCONTENT, 0, 0);
        UpdateSearchSelection(dialog, *panel);
        SetDlgItemTextW(dialog, IDC_SEARCH_STATUS, L"按 Enter 搜索。");
    } else if (command == IDC_SEARCH_RESULTS && notification == LBN_SELCHANGE) {
        UpdateSearchSelection(dialog, *panel);
    } else if (command == IDC_SEARCH_OPEN || (command == IDC_SEARCH_RESULTS && notification == LBN_DBLCLK)) {
        if (const auto* result = SelectedResult(dialog, *panel); result && !desktop::OpenReference(dialog, result->path)) {
            SetDlgItemTextW(dialog, IDC_SEARCH_STATUS, L"无法打开此项目，请检查原路径。");
        }
    } else {
        return FALSE;
    }
    return TRUE;
}

void ShowLocations(HWND dialog, const Manager& manager) {
    const auto config = manager.store.ConfigDirectory();
    const auto plugins = manager.store.Root();
    const auto notes = manager.store.NotesFile();
    SetDlgItemTextW(dialog, IDC_PLUGIN_CONFIG, config.empty() ? L"未设置" : config.c_str());
    SetDlgItemTextW(dialog, IDC_PLUGIN_FOLDER, plugins.empty() ? L"未设置" : plugins.c_str());
    SetDlgItemTextW(dialog, IDC_PLUGIN_NOTES, notes.empty() ? L"未设置" : notes.c_str());
}

void OpenLocation(HWND dialog, const std::filesystem::path& path, bool selectFile) {
    std::error_code error;
    const auto target = selectFile && !std::filesystem::exists(path, error) ? path.parent_path() : path;
    error.clear();
    if (target.empty() || !std::filesystem::exists(target, error) || error) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"这个位置还不存在。保存一次内容后会自动创建。");
        return;
    }
    const auto argument = selectFile && std::filesystem::is_regular_file(path, error)
        ? L"/select," + path.wstring() : target.wstring();
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(dialog, L"open", L"explorer.exe", argument.c_str(),
                                                nullptr, SW_SHOWNORMAL)) <= 32) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"无法打开这个位置。");
    }
}

std::wstring NotesText(const std::vector<Note>& notes) {
    return todo::SerializeLocal(notes);
}

std::vector<Note> ParseNotes(std::wstring_view stored) {
    return todo::ParseLocal(stored);
}

bool NoteVisible(const Note& note, NoteView view) {
    return todo::Visible(note, view);
}

int NoteCount(const std::vector<Note>& notes, NoteView view) {
    return todo::Count(notes, view);
}

bool SaveNotes(HWND dialog, NotesPanel& panel) {
    if (panel.org) return true;
    const bool saved = panel.store.SaveNotes(panel.package.id, NotesText(panel.notes));
    SetDlgItemTextW(dialog, IDC_NOTES_STATUS, saved ? L"已保存到本机。" : L"保存失败，改动仍在窗口中。");
    if (saved) panel.dirty = false;
    return saved;
}

void RefreshNotes(HWND dialog, NotesPanel& panel) {
    const auto titles = std::array{
        std::pair{IDC_NOTES_ALL, L"全部 "},
        std::pair{IDC_NOTES_TODAY, L"今天 "},
        std::pair{IDC_NOTES_IMPORTANT, L"重要 "},
        std::pair{IDC_NOTES_DONE, L"已完成 "}};
    const auto views = std::array{NoteView::All, NoteView::Today, NoteView::Important, NoteView::Done};
    for (std::size_t index = 0; index < titles.size(); ++index) {
        const auto label = std::wstring(titles[index].second) + std::to_wstring(NoteCount(panel.notes, views[index]));
        SetDlgItemTextW(dialog, titles[index].first, label.c_str());
    }
    panel.visible.clear();
    const HWND list = GetDlgItem(dialog, IDC_NOTES_LIST);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (std::size_t index = 0; index < panel.notes.size(); ++index) {
        if (!NoteVisible(panel.notes[index], panel.view)) continue;
        panel.visible.push_back(index);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(panel.notes[index].text.c_str()));
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    const bool empty = panel.visible.empty();
    ShowWindow(list, empty ? SW_HIDE : SW_SHOW);
    const auto* message = panel.view == NoteView::Done ? L"没有已完成的待办。" :
        panel.view == NoteView::Today ? L"今天没有待办。" :
        panel.view == NoteView::Important ? L"没有重要的待办。" : L"没有待办。";
    SetDlgItemTextW(dialog, IDC_NOTES_EMPTY, empty ? message : L"");
    ShowWindow(GetDlgItem(dialog, IDC_NOTES_EMPTY), empty ? SW_SHOW : SW_HIDE);
    const bool done = !panel.org && std::any_of(panel.notes.begin(), panel.notes.end(),
                                  [](const auto& note) { return note.mark == L'x'; });
    EnableWindow(GetDlgItem(dialog, IDC_NOTES_CLEAR), done);
    EnableWindow(GetDlgItem(dialog, IDC_NOTES_DRAFT), !panel.org);
    // A cue banner does not change the edit text, so refreshing the list cannot
    // post another change notification and refresh again.
    SendDlgItemMessageW(dialog, IDC_NOTES_DRAFT, EM_SETCUEBANNER, TRUE,
                        reinterpret_cast<LPARAM>(panel.org ? L"Org 待办为只读" : L"+  添加待办"));
}

void AddNote(HWND dialog, NotesPanel& panel) {
    if (panel.org) return;
    std::array<wchar_t, 241> text{};
    if (!GetDlgItemTextW(dialog, IDC_NOTES_DRAFT, text.data(), static_cast<int>(text.size()))) return;
    const auto body = text::Trim(std::wstring_view(text.data()));
    if (body.empty()) return;
    Note note;
    note.today = panel.view == NoteView::Today;
    note.mark = panel.view == NoteView::Important ? L'!' : panel.view == NoteView::Done ? L'x' : L' ';
    note.text = std::wstring(body);
    panel.notes.insert(panel.notes.begin(), std::move(note));
    panel.dirty = true;
    SetDlgItemTextW(dialog, IDC_NOTES_DRAFT, L"");
    RefreshNotes(dialog, panel);
    SaveNotes(dialog, panel);
}

void PaintNote(const DRAWITEMSTRUCT& item, const NotesPanel& panel) {
    const auto& colors = themes::Colors();
    const bool selected = item.itemState & ODS_SELECTED;
    SetDCBrushColor(item.hDC, selected ? colors.selection : colors.canvas);
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (item.itemID >= panel.visible.size()) return;
    const auto& note = panel.notes[panel.visible[item.itemID]];
    const int height = item.rcItem.bottom - item.rcItem.top;
    RECT box{item.rcItem.left + 10, item.rcItem.top + (height - 14) / 2,
             item.rcItem.left + 24, item.rcItem.top + (height - 14) / 2 + 14};
    SelectObject(item.hDC, GetStockObject(DC_PEN));
    SetDCPenColor(item.hDC, note.mark == L'x' ? colors.muted : colors.accent);
    SelectObject(item.hDC, GetStockObject(HOLLOW_BRUSH));
    RoundRect(item.hDC, box.left, box.top, box.right, box.bottom, 4, 4);
    SetBkMode(item.hDC, TRANSPARENT);
    const auto font = reinterpret_cast<HFONT>(SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
    if (font) SelectObject(item.hDC, font);
    if (note.mark == L'x') {
        SetTextColor(item.hDC, colors.accent);
        DrawTextW(item.hDC, L"\x2713", -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else if (note.mark == L'!') {
        RECT star{box.right + 4, item.rcItem.top, box.right + 18, item.rcItem.bottom};
        SetTextColor(item.hDC, RGB(232, 176, 64));
        DrawTextW(item.hDC, L"\x2605", -1, &star, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    RECT label{box.right + (note.mark == L'!' ? 20 : 8), item.rcItem.top, item.rcItem.right - 8, item.rcItem.bottom};
    SetTextColor(item.hDC, note.mark == L'x' ? colors.muted : colors.ink);
    const auto caption = note.file.empty() ? note.text : note.text + L"  ·  " + note.file;
    DrawTextW(item.hDC, caption.c_str(), -1, &label,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

void LoadOrg(HWND dialog, NotesPanel& panel) {
    std::array<wchar_t, MAX_PATH> folder{};
    std::array<wchar_t, 241> filter{};
    GetDlgItemTextW(dialog, IDC_NOTES_ORG, folder.data(), static_cast<int>(folder.size()));
    GetDlgItemTextW(dialog, IDC_NOTES_FILTER, filter.data(), static_cast<int>(filter.size()));
    panel.folder = text::Trim(std::wstring_view(folder.data()));
    panel.filter = std::wstring(text::Trim(std::wstring_view(filter.data())));
    if (panel.folder.empty()) {
        panel.org = false;
        const auto stored = panel.store.ReadNotes(panel.package.id);
        panel.notes = stored ? ParseNotes(*stored) : std::vector<Note>{};
        RefreshNotes(dialog, panel);
        SetDlgItemTextW(dialog, IDC_NOTES_STATUS, stored ? L"显示本机待办。" : L"无法读取本机待办。");
        return;
    }
    const auto result = orgtasks::ReadFolder(panel.folder, panel.filter);
    if (result.missing) {
        SetDlgItemTextW(dialog, IDC_NOTES_STATUS, L"找不到这个 Org 文件夹。");
        return;
    }
    panel.org = true;
    panel.notes = todo::FromOrg(result);
    panel.dirty = false;
    RefreshNotes(dialog, panel);
    auto status = L"读取到 " + std::to_wstring(panel.notes.size()) + L" 条 Org 待办，只读。";
    if (result.limited) status += L"结果已达到上限。";
    SetDlgItemTextW(dialog, IDC_NOTES_STATUS, status.c_str());
}

std::optional<std::filesystem::path> BrowseOrg(HWND dialog) {
    std::array<wchar_t, MAX_PATH> chosen{};
    BROWSEINFOW browse{};
    browse.hwndOwner = dialog;
    browse.pszDisplayName = chosen.data();
    browse.lpszTitle = L"选择存放 .org 文件的文件夹";
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    const auto selected = SHBrowseForFolderW(&browse);
    if (!selected) return std::nullopt;
    std::array<wchar_t, MAX_PATH> path{};
    const bool copied = SHGetPathFromIDListW(selected, path.data());
    CoTaskMemFree(selected);
    if (!copied) return std::nullopt;
    return std::filesystem::path(path.data());
}

struct TodoSettingsPanel {
    std::filesystem::path layoutFile;
    todo::Settings settings;
};

INT_PTR CALLBACK TodoSettingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* panel = reinterpret_cast<TodoSettingsPanel*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(panel));
        CheckDlgButton(dialog, IDC_TODO_ENABLE, panel->settings.enabled ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemTextW(dialog, IDC_TODO_ORG, panel->settings.orgFolder.c_str());
        SetDlgItemTextW(dialog, IDC_TODO_FILTER, panel->settings.filter.c_str());
        SendDlgItemMessageW(dialog, IDC_TODO_ORG, EM_SETLIMITTEXT, MAX_PATH - 1, 0);
        SendDlgItemMessageW(dialog, IDC_TODO_FILTER, EM_SETLIMITTEXT, 240, 0);
        SetDlgItemTextW(dialog, IDC_TODO_STATUS, panel->settings.orgFolder.empty()
            ? L"本机待办保存于插件数据目录。" : L"Org 待办由所选文件夹读取。\r\n完成状态由 Org 文件管理。");
        return TRUE;
    }
    auto* panel = reinterpret_cast<TodoSettingsPanel*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!panel) return FALSE;
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_BROWSE) {
        if (const auto folder = BrowseOrg(dialog)) SetDlgItemTextW(dialog, IDC_TODO_ORG, folder->c_str());
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDOK) {
        std::array<wchar_t, MAX_PATH> folder{};
        std::array<wchar_t, 241> filter{};
        GetDlgItemTextW(dialog, IDC_TODO_ORG, folder.data(), static_cast<int>(folder.size()));
        GetDlgItemTextW(dialog, IDC_TODO_FILTER, filter.data(), static_cast<int>(filter.size()));
        auto settings = panel->settings;
        settings.enabled = IsDlgButtonChecked(dialog, IDC_TODO_ENABLE) == BST_CHECKED;
        settings.orgFolder = text::Trim(std::wstring_view(folder.data()));
        settings.filter = std::wstring(text::Trim(std::wstring_view(filter.data())));
        if (settings.filter.empty()) settings.filter = L"status:TODO deadline:today";
        if (!SaveTodoSettings(panel->layoutFile, settings)) {
            SetDlgItemTextW(dialog, IDC_TODO_STATUS, L"保存失败，请检查插件数据目录。\r\n设置仍保留在当前窗口。");
            return TRUE;
        }
        panel->settings = std::move(settings);
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

[[maybe_unused]] INT_PTR CALLBACK NotesProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* panel = reinterpret_cast<NotesPanel*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        SetWindowTextW(dialog, panel->package.name.c_str());
        SendDlgItemMessageW(dialog, IDC_NOTES_DRAFT, EM_SETLIMITTEXT, 240, 0);
        SendDlgItemMessageW(dialog, IDC_NOTES_ORG, EM_SETLIMITTEXT, MAX_PATH - 1, 0);
        SendDlgItemMessageW(dialog, IDC_NOTES_FILTER, EM_SETLIMITTEXT, 240, 0);
        SetDlgItemTextW(dialog, IDC_NOTES_FILTER, L"status:TODO deadline:today");
        const auto dpi = GetDpiForWindow(dialog);
        SendDlgItemMessageW(dialog, IDC_NOTES_LIST, LB_SETITEMHEIGHT, 0, MulDiv(28, dpi, 96));
        RefreshNotes(dialog, *panel);
        return TRUE;
    }
    auto* panel = reinterpret_cast<NotesPanel*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!panel) return FALSE;
    if (message == WM_MEASUREITEM) {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (item && item->CtlID == IDC_NOTES_LIST) {
            item->itemHeight = MulDiv(28, GetDpiForWindow(dialog), 96);
            return TRUE;
        }
        return FALSE;
    }
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item.CtlID == IDC_NOTES_LIST) {
            PaintNote(item, *panel);
            return TRUE;
        }
        if (item.CtlID == IDC_NOTES_COLORS) {
            const int width = item.rcItem.right - item.rcItem.left;
            const int slot = std::max(1, width / static_cast<int>(noteColors.size()));
            RECT block = item.rcItem;
            for (const auto color : noteColors) {
                block.right = std::min(item.rcItem.right, block.left + slot - 3);
                SetDCBrushColor(item.hDC, color);
                FillRect(item.hDC, &block, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                block.left += slot;
            }
            return TRUE;
        }
        return FALSE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_NOTES_DRAFT && HIWORD(wParam) == EN_CHANGE) {
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        if (!panel->dirty || SaveNotes(dialog, *panel) ||
            MessageBoxW(dialog, L"关闭并放弃未保存的修改？", panel->package.name.c_str(),
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            EndDialog(dialog, IDCANCEL);
        }
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    const auto command = LOWORD(wParam);
    if (command == IDOK || (command == IDC_NOTES_DRAFT && HIWORD(wParam) == EN_CHANGE)) {
        if (command == IDOK) AddNote(dialog, *panel);
        return TRUE;
    }
    if (command >= IDC_NOTES_ALL && command <= IDC_NOTES_DONE) {
        panel->view = static_cast<NoteView>(command - IDC_NOTES_ALL);
        RefreshNotes(dialog, *panel);
        return TRUE;
    }
    if (command == IDC_NOTES_LIST && HIWORD(wParam) == LBN_DBLCLK) {
        const auto row = SendDlgItemMessageW(dialog, IDC_NOTES_LIST, LB_GETCURSEL, 0, 0);
        if (row < 0 || static_cast<std::size_t>(row) >= panel->visible.size()) return TRUE;
        auto& note = panel->notes[panel->visible[static_cast<std::size_t>(row)]];
        if (panel->org) {
            if (!note.path.empty() && reinterpret_cast<INT_PTR>(ShellExecuteW(
                    dialog, L"open", note.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                SetDlgItemTextW(dialog, IDC_NOTES_STATUS, L"无法打开这个 Org 文件。");
            }
            return TRUE;
        }
        note.mark = note.mark == L'x' ? L' ' : L'x';
        panel->dirty = true;
        RefreshNotes(dialog, *panel);
        SaveNotes(dialog, *panel);
        return TRUE;
    }
    if (command == IDC_NOTES_CLEAR) {
        if (panel->org) return TRUE;
        const auto before = panel->notes.size();
        std::erase_if(panel->notes, [](const auto& note) { return note.mark == L'x'; });
        if (panel->notes.size() == before) return TRUE;
        panel->dirty = true;
        RefreshNotes(dialog, *panel);
        SaveNotes(dialog, *panel);
        return TRUE;
    }
    if (command == IDC_NOTES_BROWSE) {
        if (const auto folder = BrowseOrg(dialog)) SetDlgItemTextW(dialog, IDC_NOTES_ORG, folder->c_str());
        return TRUE;
    }
    if (command == IDC_NOTES_APPLY) {
        LoadOrg(dialog, *panel);
        return TRUE;
    }
    return FALSE;
}

INT_PTR CALLBACK PanelProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        const auto* panel = reinterpret_cast<Panel*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(panel));
        SetWindowTextW(dialog, panel->package.name.c_str());
        SendDlgItemMessageW(dialog, IDC_PANEL_TEXT, EM_SETLIMITTEXT, maxTextLength, 0);
        SetDlgItemTextW(dialog, IDC_PANEL_TEXT, panel->text.c_str());
        SendDlgItemMessageW(dialog, IDC_PANEL_TEXT, EM_SETMODIFY, FALSE, 0);
        return TRUE;
    }
    const auto* panel = reinterpret_cast<const Panel*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!panel) return FALSE;
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        if (!SendDlgItemMessageW(dialog, IDC_PANEL_TEXT, EM_GETMODIFY, 0, 0) ||
            MessageBoxW(dialog, L"关闭并放弃本次修改？", panel->package.name.c_str(),
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            EndDialog(dialog, IDCANCEL);
        }
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDOK) {
        const HWND edit = GetDlgItem(dialog, IDC_PANEL_TEXT);
        const int length = GetWindowTextLengthW(edit);
        std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
        text.resize(GetWindowTextW(edit, text.data(), length + 1));
        const bool saved = panel->store.SaveText(panel->package.id, text);
        SetDlgItemTextW(dialog, IDC_PANEL_STATUS, saved ? L"内容已保存到本机。" : L"保存失败，内容仍在窗口中。");
        if (saved) SendMessageW(edit, EM_SETMODIFY, FALSE, 0);
        return TRUE;
    }
    return FALSE;
}

const Package* Selected(HWND dialog, const Manager& manager) {
    const auto choice = SendDlgItemMessageW(dialog, IDC_PLUGIN_LIST, LB_GETCURSEL, 0, 0);
    return choice >= 0 && static_cast<std::size_t>(choice) < manager.packages.size()
        ? &manager.packages[choice] : nullptr;
}

void RefreshDetails(HWND dialog, const Manager& manager) {
    const auto* plugin = Selected(dialog, manager);
    const bool enabled = plugin && manager.store.Enabled(plugin->id);
    EnableWindow(GetDlgItem(dialog, IDC_PLUGIN_ENABLE), plugin != nullptr);
    SetDlgItemTextW(dialog, IDC_PLUGIN_ENABLE, enabled ? L"停用" : L"启用");
    EnableWindow(GetDlgItem(dialog, IDC_PLUGIN_OPEN), enabled);
    EnableWindow(GetDlgItem(dialog, IDC_PLUGIN_UNINSTALL), plugin && !IsBundled(plugin->id));
    const auto description = plugin ? plugin->description + L"\r\n\r\n版本 " + std::to_wstring(plugin->version)
                                    : std::wstring(L"请选择插件。");
    SetDlgItemTextW(dialog, IDC_PLUGIN_DESCRIPTION, description.c_str());
}

void Reload(HWND dialog, Manager& manager, std::string_view selected = {}) {
    manager.packages = manager.store.Installed();
    for (const auto resourceId : {IDR_FENCE_SEARCH_MANIFEST, IDR_NOTES_MANIFEST}) {
        const auto resource = FindResourceW(manager.instance, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
        if (!resource) continue;
        const DWORD size = SizeofResource(manager.instance, resource);
        const auto handle = LoadResource(manager.instance, resource);
        const auto* data = handle ? static_cast<const char*>(LockResource(handle)) : nullptr;
        auto bundled = data ? Parse(std::string_view(data, size)) : std::nullopt;
        if (bundled && IsBundled(bundled->id)) manager.packages.insert(manager.packages.begin(), std::move(*bundled));
    }
    const HWND list = GetDlgItem(dialog, IDC_PLUGIN_LIST);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    LRESULT index = 0;
    for (const auto& plugin : manager.packages) {
        const auto label = plugin.name + (manager.store.Enabled(plugin.id) ? L" · 已启用" : L" · 已停用");
        const auto slot = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (slot < 0) break;
        if (plugin.id == selected) index = slot;
    }
    SendMessageW(list, LB_SETCURSEL, index, 0);
    RefreshDetails(dialog, manager);
}

void Install(HWND dialog, Manager& manager) {
    std::array<wchar_t, 32768> filename{};
    OPENFILENAMEW chooser{};
    chooser.lStructSize = sizeof(chooser);
    chooser.hwndOwner = dialog;
    chooser.lpstrFilter = L"插件清单 (*.ini)\0*.ini\0\0";
    chooser.lpstrFile = filename.data();
    chooser.nMaxFile = static_cast<DWORD>(filename.size());
    chooser.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&chooser)) return;
    const auto content = ReadFile(filename.data(), maxManifestBytes);
    auto result = content ? manager.store.Install(*content) : InstallResult::Invalid;
    if (result == InstallResult::ConfirmationNeeded &&
        MessageBoxW(dialog, L"替换已安装的同名插件？插件数据会保留。", L"插件管理",
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
        result = manager.store.Install(*content, true);
    }
    switch (result) {
    case InstallResult::Success:
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"插件已安装。新插件可从列表启用。");
        Reload(dialog, manager, Parse(*content)->id);
        break;
    case InstallResult::Invalid:
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"插件清单无效，或声明了当前宿主不支持的接口。");
        break;
    case InstallResult::BundledId:
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"这个标识由随应用内置的插件使用。");
        break;
    case InstallResult::Older:
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"所选插件版本早于当前安装的版本。");
        break;
    case InstallResult::WriteFailed:
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"安装失败，请检查存储位置。");
        break;
    case InstallResult::ConfirmationNeeded:
        break;
    }
}

INT_PTR CALLBACK ManagerProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* manager = reinterpret_cast<Manager*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(manager));
        ShowLocations(dialog, *manager);
        Reload(dialog, *manager);
        return TRUE;
    }
    auto* manager = reinterpret_cast<Manager*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!manager || message != WM_COMMAND) return FALSE;
    switch (LOWORD(wParam)) {
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case IDC_PLUGIN_LIST:
        if (HIWORD(wParam) == LBN_SELCHANGE) RefreshDetails(dialog, *manager);
        return TRUE;
    case IDC_PLUGIN_INSTALL:
        Install(dialog, *manager);
        return TRUE;
    case IDC_PLUGIN_ENABLE:
        if (const auto* plugin = Selected(dialog, *manager)) {
            const auto id = plugin->id;
            const bool enable = !manager->store.Enabled(id);
            if (manager->store.SetEnabled(id, enable)) {
                if (id == bundledNotesId) {
                    auto settings = ReadTodoSettings(manager->layoutFile);
                    settings.enabled = enable;
                    SaveTodoSettings(manager->layoutFile, settings);
                }
                SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, enable ? L"已启用插件。" : L"已停用插件。");
                Reload(dialog, *manager, id);
            } else {
                SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"无法保存插件状态。");
            }
        }
        return TRUE;
    case IDC_PLUGIN_OPEN:
        if (const auto* plugin = Selected(dialog, *manager); plugin && manager->store.Enabled(plugin->id)) {
            if (plugin->panel == PanelKind::FenceSearch) {
                SearchPanel panel{manager->searchSource, {}};
                ui::ShowDialog(manager->instance, MAKEINTRESOURCEW(IDD_FENCE_SEARCH), dialog, SearchProc,
                                reinterpret_cast<LPARAM>(&panel));
                return TRUE;
            }
            if (plugin->id == bundledNotesId) {
                OpenTodoSettings(manager->instance, dialog, manager->layoutFile);
                return TRUE;
            }
            const auto text = manager->store.ReadText(plugin->id);
            if (text) {
                Panel panel{manager->store, *plugin, *text};
                ui::ShowDialog(manager->instance, MAKEINTRESOURCEW(IDD_TEXT_PANEL), dialog, PanelProc,
                                reinterpret_cast<LPARAM>(&panel));
            } else {
                SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"无法读取插件数据，原数据已保留。");
            }
        }
        return TRUE;
    case IDC_PLUGIN_UNINSTALL:
        if (const auto* plugin = Selected(dialog, *manager); plugin && !IsBundled(plugin->id) &&
            MessageBoxW(dialog, L"卸载所选插件？插件数据会保留。", L"插件管理",
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            const bool removed = manager->store.Uninstall(plugin->id);
            Reload(dialog, *manager);
            SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, removed ? L"已卸载插件。" : L"无法卸载插件。");
        }
        return TRUE;
    case IDC_PLUGIN_OPEN_CONFIG:
        OpenLocation(dialog, manager->store.ConfigDirectory(), false);
        return TRUE;
    case IDC_PLUGIN_OPEN_FOLDER:
        OpenLocation(dialog, manager->store.Root(), false);
        return TRUE;
    case IDC_PLUGIN_OPEN_NOTES:
        OpenLocation(dialog, manager->store.NotesFile(), true);
        return TRUE;
    default:
        return FALSE;
    }
}
}

todo::Settings ReadTodoSettings(const std::filesystem::path& layoutFile) {
    Store store(layoutFile);
    todo::Settings settings;
    if (const auto stored = store.ReadText("notes-config")) {
        if (const auto parsed = todo::ParseSettings(*stored)) settings = *parsed;
    } else {
        settings.enabled = store.Enabled(bundledNotesId);
    }
    return settings;
}

bool SaveTodoSettings(const std::filesystem::path& layoutFile, const todo::Settings& settings) {
    Store store(layoutFile);
    return store.SaveText("notes-config", todo::SerializeSettings(settings)) &&
        store.SetEnabled(bundledNotesId, settings.enabled);
}

TodoData ReadTodoData(const std::filesystem::path& layoutFile) {
    TodoData data;
    data.settings = ReadTodoSettings(layoutFile);
    Store store(layoutFile);
    if (data.settings.orgFolder.empty()) {
        const auto stored = store.ReadNotes(bundledNotesId);
        data.items = stored ? todo::ParseLocal(*stored) : std::vector<todo::Item>{};
        return data;
    }
    const auto result = orgtasks::ReadFolder(data.settings.orgFolder, data.settings.filter);
    data.missing = result.missing;
    data.limited = result.limited;
    data.org = !result.missing;
    if (!result.missing) data.items = todo::FromOrg(result);
    return data;
}

void OpenTodoSettings(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile) {
    TodoSettingsPanel panel{layoutFile, ReadTodoSettings(layoutFile)};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_TODO_SETTINGS), owner, TodoSettingsProc,
                   reinterpret_cast<LPARAM>(&panel));
}

void OpenManager(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile, SearchSource source) {
    Manager manager{instance, Store(layoutFile), layoutFile, {}, std::move(source)};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_PLUGIN_MANAGER), owner, ManagerProc,
                    reinterpret_cast<LPARAM>(&manager));
}
}
