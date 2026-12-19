#include "dialog_style.h"
#include "plugins.h"
#include "color_picker.h"
#include "desktop_picker.h"
#include "org_tasks.h"
#include "plugin_store.h"
#include "plugins_ids.h"
#include "text_match.h"
#include "todo_plugin_api.h"
#include "todo_tasks.h"
#include "ui_theme.h"

#include <shlobj.h>
#include <shellapi.h>
#include <commdlg.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <optional>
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
    std::function<void()> modulesChanged;
    std::function<void()> settingsSaved;
    std::function<void()> modulesReady;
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
    SetDlgItemTextW(dialog, IDC_PLUGIN_CONFIG, config.empty() ? L"未设置" : config.c_str());
    SetDlgItemTextW(dialog, IDC_PLUGIN_FOLDER, plugins.empty() ? L"未设置" : plugins.c_str());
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
    HINSTANCE instance = nullptr;
    bool showingLastPlace = false;
    std::wstring placeFolder;
};

int CALLBACK AddTodoFont(const LOGFONTW* font, const TEXTMETRICW*, DWORD, LPARAM data) {
    const auto combo = reinterpret_cast<HWND>(data);
    if (font->lfFaceName[0] != L'@' &&
        SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
            reinterpret_cast<LPARAM>(font->lfFaceName)) == CB_ERR) {
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(font->lfFaceName));
    }
    return 1;
}

void PaintTodoSwatch(HWND dialog, const DRAWITEMSTRUCT& item, bool set, COLORREF color, const wchar_t* empty) {
    const auto& palette = themes::Colors();
    const int saved = SaveDC(item.hDC);
    const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, set ? color : palette.field);
    FillRect(item.hDC, &item.rcItem, brush);
    SetDCBrushColor(item.hDC, palette.edge);
    FrameRect(item.hDC, &item.rcItem, brush);
    if (!set) {
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, palette.muted);
        if (const auto font = SendMessageW(dialog, WM_GETFONT, 0, 0))
            SelectObject(item.hDC, reinterpret_cast<HFONT>(font));
        auto bounds = item.rcItem;
        DrawTextW(item.hDC, empty, -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    RestoreDC(item.hDC, saved);
}

bool TodoSwatchSet(const TodoSettingsPanel& panel, int id) {
    if (id == IDC_TODO_BUTTON) return panel.settings.hasButtonFill;
    if (id == IDC_TODO_BUTTON_TEXT) return panel.settings.hasButtonText;
    if (id == IDC_TODO_TITLE_COLOR) return panel.settings.hasTitleColor;
    return panel.settings.hasFileColor;
}

COLORREF TodoSwatchColor(const TodoSettingsPanel& panel, int id) {
    if (id == IDC_TODO_BUTTON) return panel.settings.buttonFill;
    if (id == IDC_TODO_BUTTON_TEXT) return panel.settings.buttonText;
    if (id == IDC_TODO_TITLE_COLOR) return panel.settings.titleColor;
    return panel.settings.hasFileColor ? panel.settings.fileColor : todo::DefaultFileColor();
}

void SetTodoSwatch(TodoSettingsPanel& panel, int id, bool set, COLORREF color) {
    if (id == IDC_TODO_BUTTON) {
        panel.settings.hasButtonFill = set;
        if (set) panel.settings.buttonFill = color;
    } else if (id == IDC_TODO_BUTTON_TEXT) {
        panel.settings.hasButtonText = set;
        if (set) panel.settings.buttonText = color;
    } else if (id == IDC_TODO_TITLE_COLOR) {
        panel.settings.hasTitleColor = set;
        if (set) panel.settings.titleColor = color;
    } else {
        panel.settings.hasFileColor = set;
        if (set) panel.settings.fileColor = color;
    }
}

void ChooseTodoColor(HWND dialog, TodoSettingsPanel& panel, int id) {
    const bool set = TodoSwatchSet(panel, id);
    const COLORREF current = TodoSwatchColor(panel, id);
    const COLORREF start = set ? current : (id == IDC_TODO_BUTTON ? themes::Colors().card : themes::Colors().ink);
    const auto chosen = colorpicker::Edit(panel.instance, dialog, start);
    if (!chosen) return;
    SetTodoSwatch(panel, id, true, *chosen);
    InvalidateRect(GetDlgItem(dialog, id), nullptr, FALSE);
}

void FillTodoFonts(HWND dialog, int id, const std::wstring& selected) {
    const HWND fonts = GetDlgItem(dialog, id);
    LOGFONTW query{};
    query.lfCharSet = DEFAULT_CHARSET;
    const auto dc = GetDC(dialog);
    EnumFontFamiliesExW(dc, &query, AddTodoFont, reinterpret_cast<LPARAM>(fonts), 0);
    ReleaseDC(dialog, dc);
    SendMessageW(fonts, CB_LIMITTEXT, 31, 0);
    if (!selected.empty()) SetWindowTextW(fonts, selected.c_str());
}

std::filesystem::path OrgInDialog(HWND dialog) {
    std::array<wchar_t, MAX_PATH> folder{};
    GetDlgItemTextW(dialog, IDC_TODO_ORG, folder.data(), static_cast<int>(folder.size()));
    return std::filesystem::path(text::Trim(std::wstring_view(folder.data())));
}

std::wstring ComboText(HWND dialog, int id) {
    const HWND control = GetDlgItem(dialog, id);
    const int length = static_cast<int>(SendMessageW(control, WM_GETTEXTLENGTH, 0, 0));
    std::wstring text(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    GetWindowTextW(control, text.data(), static_cast<int>(text.size()));
    text.resize(std::wcslen(text.c_str()));
    return std::wstring(text::Trim(std::wstring_view(text)));
}

std::wstring NormalizedPlaceFile(std::wstring file) {
    auto folded = file;
    for (auto& character : folded) character = static_cast<wchar_t>(towlower(character));
    return folded == L"inbox.org" ? std::wstring{} : file;
}

void FillPlaceFiles(HWND dialog, const std::filesystem::path& folder, const std::wstring& selected) {
    const HWND list = GetDlgItem(dialog, IDC_TODO_PLACE_FILE);
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    const auto files = orgtasks::OrgFiles(folder);
    const auto wanted = selected.empty() ? std::wstring(L"inbox.org") : selected;
    int chosen = -1;
    int inbox = 0;
    for (int index = 0; index < static_cast<int>(files.size()); ++index) {
        const auto& name = files[static_cast<std::size_t>(index)];
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        if (name == L"inbox.org") inbox = index;
        if (name == wanted) chosen = index;
    }
    if (!files.empty()) SendMessageW(list, CB_SETCURSEL, chosen < 0 ? inbox : chosen, 0);
}

void FillPlaceParents(HWND dialog, const std::filesystem::path& folder, const std::wstring& file,
                      const std::wstring& selected) {
    const HWND list = GetDlgItem(dialog, IDC_TODO_PLACE_PARENT);
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"顶层（H1）"));
    const auto path = file.empty() ? folder / L"inbox.org" : folder / file;
    for (const auto& headline : orgtasks::Headlines(folder, path)) {
        std::wstring label(static_cast<std::size_t>(std::max(0, headline.level - 1)), L'　');
        label += L"H" + std::to_wstring(headline.level) + L" · " + headline.title;
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    int chosen = 0;
    int level = 0;
    std::wstring title;
    if (todo::ParsePlaceParent(selected, level, title)) {
        const auto count = static_cast<int>(SendMessageW(list, CB_GETCOUNT, 0, 0));
        for (int index = 1; index < count; ++index) {
            const auto length = SendMessageW(list, CB_GETLBTEXTLEN, index, 0);
            if (length <= 0) continue;
            std::wstring label(static_cast<std::size_t>(length) + 1, L'\0');
            SendMessageW(list, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(label.data()));
            label.resize(static_cast<std::size_t>(length));
            int foundLevel = 0;
            std::wstring found;
            if (todo::ParentFromLabel(label, foundLevel, found) && foundLevel == level && found == title) {
                chosen = index;
                break;
            }
        }
    }
    SendMessageW(list, CB_SETCURSEL, chosen, 0);
}

void ShowPlace(HWND dialog, TodoSettingsPanel& panel) {
    const bool last = SendDlgItemMessageW(dialog, IDC_TODO_PLACE_MODE, CB_GETCURSEL, 0, 0) == 1;
    const auto& file = last ? panel.settings.lastFile : panel.settings.defaultFile;
    const auto& parent = last ? panel.settings.lastParent : panel.settings.defaultParent;
    FillPlaceFiles(dialog, OrgInDialog(dialog), file);
    FillPlaceParents(dialog, OrgInDialog(dialog), ComboText(dialog, IDC_TODO_PLACE_FILE), parent);
    panel.placeFolder = OrgInDialog(dialog).native();
}

void RefreshPlaceFolder(HWND dialog, TodoSettingsPanel& panel) {
    const auto folder = OrgInDialog(dialog).native();
    if (folder == panel.placeFolder) return;
    auto file = NormalizedPlaceFile(ComboText(dialog, IDC_TODO_PLACE_FILE));
    int level = 0;
    std::wstring title;
    const auto parent = todo::ParentFromLabel(ComboText(dialog, IDC_TODO_PLACE_PARENT), level, title)
        ? todo::PlaceParentKey(level, title) : std::wstring();
    FillPlaceFiles(dialog, folder, file);
    FillPlaceParents(dialog, folder, ComboText(dialog, IDC_TODO_PLACE_FILE), parent);
    panel.placeFolder = folder;
}

void StoreVisiblePlace(HWND dialog, TodoSettingsPanel& panel) {
    auto file = NormalizedPlaceFile(ComboText(dialog, IDC_TODO_PLACE_FILE));
    int level = 0;
    std::wstring title;
    const auto parent = todo::ParentFromLabel(ComboText(dialog, IDC_TODO_PLACE_PARENT), level, title)
        ? todo::PlaceParentKey(level, title) : std::wstring();
    if (panel.showingLastPlace) {
        panel.settings.lastFile = std::move(file);
        panel.settings.lastParent = parent;
    } else {
        panel.settings.defaultFile = std::move(file);
        panel.settings.defaultParent = parent;
    }
}

INT_PTR CALLBACK TodoSettingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* panel = reinterpret_cast<TodoSettingsPanel*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(panel));
        CheckDlgButton(dialog, IDC_TODO_ENABLE, panel->settings.enabled ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_TODO_PLAIN, panel->settings.plainHeadlines ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemTextW(dialog, IDC_TODO_ORG, panel->settings.orgFolder.c_str());
        SetDlgItemTextW(dialog, IDC_TODO_FILTER, panel->settings.filter.c_str());
        SetDlgItemTextW(dialog, IDC_TODO_IMAGE, panel->settings.imageFolder.c_str());
        FillTodoFonts(dialog, IDC_TODO_BUTTON_FONT, panel->settings.buttonFont);
        FillTodoFonts(dialog, IDC_TODO_TITLE_FONT, panel->settings.titleFont);
        FillTodoFonts(dialog, IDC_TODO_FILE_FONT,
            panel->settings.fileFont.empty() ? todo::kDefaultFileFont : panel->settings.fileFont);
        CheckDlgButton(dialog, IDC_TODO_TITLE_BOLD, panel->settings.titleBold ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_TODO_FILE_BOLD, panel->settings.fileBold ? BST_CHECKED : BST_UNCHECKED);
        SendDlgItemMessageW(dialog, IDC_TODO_ORG, EM_SETLIMITTEXT, MAX_PATH - 1, 0);
        SendDlgItemMessageW(dialog, IDC_TODO_FILTER, EM_SETLIMITTEXT, 240, 0);
        SendDlgItemMessageW(dialog, IDC_TODO_IMAGE, EM_SETLIMITTEXT, MAX_PATH - 1, 0);
        constexpr const wchar_t* programs[]{L"自定义", L"VS Code", L"Emacs"};
        const auto programList = GetDlgItem(dialog, IDC_TODO_PROGRAM);
        for (const auto* program : programs)
            SendMessageW(programList, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(program));
        const auto& command = panel->settings.externalCommand;
        int program = 0;
        if (command == L"code -g \"{file}:{line}\"") program = 1;
        else if (command == L"emacsclient -n +{line} \"{file}\"") program = 2;
        SendMessageW(programList, CB_SETCURSEL, program, 0);
        SetDlgItemTextW(dialog, IDC_TODO_COMMAND, command.c_str());
        SendDlgItemMessageW(dialog, IDC_TODO_COMMAND, EM_SETLIMITTEXT, 480, 0);
        constexpr const wchar_t* placeModes[]{L"指定位置", L"上次位置"};
        const auto placeMode = GetDlgItem(dialog, IDC_TODO_PLACE_MODE);
        for (const auto* mode : placeModes)
            SendMessageW(placeMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(mode));
        panel->showingLastPlace = panel->settings.placeUsesLast;
        SendMessageW(placeMode, CB_SETCURSEL, panel->showingLastPlace ? 1 : 0, 0);
        ShowPlace(dialog, *panel);
        SetDlgItemTextW(dialog, IDC_TODO_STATUS, panel->settings.orgFolder.empty()
            ? L"本机待办保存于插件数据目录。"
            : L"Org 待办由所选文件夹读取。筛选留空表示全部。");
        return TRUE;
    }
    auto* panel = reinterpret_cast<TodoSettingsPanel*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!panel) return FALSE;
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item.CtlID != IDC_TODO_BUTTON && item.CtlID != IDC_TODO_BUTTON_TEXT &&
            item.CtlID != IDC_TODO_TITLE_COLOR && item.CtlID != IDC_TODO_FILE_COLOR) return FALSE;
        const wchar_t* empty = item.CtlID == IDC_TODO_FILE_COLOR ? L"灰色" : L"自动";
        PaintTodoSwatch(dialog, item, TodoSwatchSet(*panel, item.CtlID), TodoSwatchColor(*panel, item.CtlID), empty);
        return TRUE;
    }
    if (message == WM_CONTEXTMENU) {
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(wParam));
        if (id != IDC_TODO_BUTTON && id != IDC_TODO_BUTTON_TEXT &&
            id != IDC_TODO_TITLE_COLOR && id != IDC_TODO_FILE_COLOR) return FALSE;
        SetTodoSwatch(*panel, id, false, 0);
        InvalidateRect(reinterpret_cast<HWND>(wParam), nullptr, FALSE);
        return TRUE;
    }
    if (message == WM_COMMAND && (LOWORD(wParam) == IDC_TODO_BUTTON || LOWORD(wParam) == IDC_TODO_BUTTON_TEXT ||
        LOWORD(wParam) == IDC_TODO_TITLE_COLOR || LOWORD(wParam) == IDC_TODO_FILE_COLOR) &&
        HIWORD(wParam) == STN_CLICKED) {
        ChooseTodoColor(dialog, *panel, LOWORD(wParam));
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_BROWSE) {
        if (const auto folder = BrowseOrg(dialog)) {
            SetDlgItemTextW(dialog, IDC_TODO_ORG, folder->c_str());
            RefreshPlaceFolder(dialog, *panel);
        }
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_ORG && HIWORD(wParam) == EN_KILLFOCUS) {
        RefreshPlaceFolder(dialog, *panel);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_BROWSE_IMAGE) {
        if (const auto folder = BrowseOrg(dialog)) SetDlgItemTextW(dialog, IDC_TODO_IMAGE, folder->c_str());
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_PROGRAM && HIWORD(wParam) == CBN_SELCHANGE) {
        const auto choice = SendDlgItemMessageW(dialog, IDC_TODO_PROGRAM, CB_GETCURSEL, 0, 0);
        if (choice == 1) SetDlgItemTextW(dialog, IDC_TODO_COMMAND, L"code -g \"{file}:{line}\"");
        else if (choice == 2) SetDlgItemTextW(dialog, IDC_TODO_COMMAND, L"emacsclient -n +{line} \"{file}\"");
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_PLACE_MODE && HIWORD(wParam) == CBN_SELCHANGE) {
        StoreVisiblePlace(dialog, *panel);
        panel->showingLastPlace = SendDlgItemMessageW(dialog, IDC_TODO_PLACE_MODE, CB_GETCURSEL, 0, 0) == 1;
        ShowPlace(dialog, *panel);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_PLACE_FILE && HIWORD(wParam) == CBN_SELCHANGE) {
        FillPlaceParents(dialog, OrgInDialog(dialog), ComboText(dialog, IDC_TODO_PLACE_FILE), {});
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDOK) {
        std::array<wchar_t, MAX_PATH> folder{};
        std::array<wchar_t, MAX_PATH> image{};
        std::array<wchar_t, 241> filter{};
        std::array<wchar_t, 32> buttonFont{};
        std::array<wchar_t, 32> titleFont{};
        std::array<wchar_t, 32> fileFont{};
        std::array<wchar_t, 481> command{};
        GetDlgItemTextW(dialog, IDC_TODO_ORG, folder.data(), static_cast<int>(folder.size()));
        GetDlgItemTextW(dialog, IDC_TODO_IMAGE, image.data(), static_cast<int>(image.size()));
        GetDlgItemTextW(dialog, IDC_TODO_FILTER, filter.data(), static_cast<int>(filter.size()));
        GetDlgItemTextW(dialog, IDC_TODO_BUTTON_FONT, buttonFont.data(), static_cast<int>(buttonFont.size()));
        GetDlgItemTextW(dialog, IDC_TODO_TITLE_FONT, titleFont.data(), static_cast<int>(titleFont.size()));
        GetDlgItemTextW(dialog, IDC_TODO_FILE_FONT, fileFont.data(), static_cast<int>(fileFont.size()));
        GetDlgItemTextW(dialog, IDC_TODO_COMMAND, command.data(), static_cast<int>(command.size()));
        auto settings = panel->settings;
        settings.enabled = IsDlgButtonChecked(dialog, IDC_TODO_ENABLE) == BST_CHECKED;
        settings.plainHeadlines = IsDlgButtonChecked(dialog, IDC_TODO_PLAIN) == BST_CHECKED;
        settings.orgFolder = text::Trim(std::wstring_view(folder.data()));
        settings.imageFolder = text::Trim(std::wstring_view(image.data()));
        settings.filter = std::wstring(text::Trim(std::wstring_view(filter.data())));
        settings.buttonFont = std::wstring(text::Trim(std::wstring_view(buttonFont.data())));
        settings.titleFont = std::wstring(text::Trim(std::wstring_view(titleFont.data())));
        settings.fileFont = std::wstring(text::Trim(std::wstring_view(fileFont.data())));
        settings.titleBold = IsDlgButtonChecked(dialog, IDC_TODO_TITLE_BOLD) == BST_CHECKED;
        settings.fileBold = IsDlgButtonChecked(dialog, IDC_TODO_FILE_BOLD) == BST_CHECKED;
        settings.externalCommand = std::wstring(text::Trim(std::wstring_view(command.data())));
        RefreshPlaceFolder(dialog, *panel);
        StoreVisiblePlace(dialog, *panel);
        settings.placeUsesLast = SendDlgItemMessageW(dialog, IDC_TODO_PLACE_MODE, CB_GETCURSEL, 0, 0) == 1;
        settings.defaultFile = panel->settings.defaultFile;
        settings.defaultParent = panel->settings.defaultParent;
        settings.lastFile = panel->settings.lastFile;
        settings.lastParent = panel->settings.lastParent;
        if (!todo::ValidPlaceFile(settings.defaultFile) || !todo::ValidPlaceFile(settings.lastFile)) {
            SetDlgItemTextW(dialog, IDC_TODO_STATUS, L"默认位置的文件必须在 Org 文件夹内。");
            return TRUE;
        }
        if (settings.buttonFont.size() >= 32 || settings.titleFont.size() >= 32 || settings.fileFont.size() >= 32) {
            SetDlgItemTextW(dialog, IDC_TODO_STATUS, L"字体名不能超过 31 个字符。");
            return TRUE;
        }
        if (settings.externalCommand.find(L'\r') != std::wstring::npos ||
            settings.externalCommand.find(L'\n') != std::wstring::npos) {
            SetDlgItemTextW(dialog, IDC_TODO_STATUS, L"打开命令不能换行。");
            return TRUE;
        }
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
    EnableWindow(GetDlgItem(dialog, IDC_PLUGIN_UNINSTALL), plugin != nullptr);
    const auto description = plugin ? plugin->description + L"\r\n\r\n版本 " + std::to_wstring(plugin->version)
                                    : std::wstring(L"请选择插件。");
    SetDlgItemTextW(dialog, IDC_PLUGIN_DESCRIPTION, description.c_str());
}

void Reload(HWND dialog, Manager& manager, std::string_view selected = {}) {
    manager.packages = manager.store.Installed();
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
    chooser.lpstrFilter = L"插件 (*.dll)\0*.dll\0\0";
    chooser.lpstrFile = filename.data();
    chooser.nMaxFile = static_cast<DWORD>(filename.size());
    chooser.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&chooser)) return;
    if (manager.modulesReady) manager.modulesReady();
    if (!InstallTodoModule(manager.layoutFile, filename.data())) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS,
            L"无法安装这个插件。它必须是当前版本支持的待办插件。");
        return;
    }
    Reload(dialog, manager, todoPluginId);
    if (manager.modulesChanged) manager.modulesChanged();
    SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"待办插件已安装，默认停用。启用后才能新建待办围栏。");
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
            if (plugin->panel == PanelKind::Todo) {
                if (OpenTodoSettings(manager->instance, dialog, manager->layoutFile) && manager->settingsSaved)
                    manager->settingsSaved();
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
        if (const auto* plugin = Selected(dialog, *manager); plugin &&
            MessageBoxW(dialog, L"卸载所选插件？插件数据会保留。", L"插件管理",
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            if (manager->modulesReady) manager->modulesReady();
            const bool removed = manager->store.Uninstall(plugin->id);
            Reload(dialog, *manager);
            if (removed && manager->modulesChanged) manager->modulesChanged();
            SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, removed ? L"已卸载插件。" : L"无法卸载插件。");
        }
        return TRUE;
    case IDC_PLUGIN_OPEN_CONFIG:
        OpenLocation(dialog, manager->store.ConfigDirectory(), false);
        return TRUE;
    case IDC_PLUGIN_OPEN_FOLDER:
        OpenLocation(dialog, manager->store.Root(), false);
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
    }
    // Shipping DeskFences.Todo.dll is not an installation. The menu follows the
    // plugin manager's enable marker, not a stale line in the settings file.
    settings.enabled = store.Enabled(bundledNotesId);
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
    const auto result = orgtasks::ReadFolder(data.settings.orgFolder, data.settings.filter, data.settings.plainHeadlines);
    data.missing = result.missing;
    data.limited = result.limited;
    data.org = !result.missing;
    if (!result.missing) data.items = todo::FromOrg(result);
    return data;
}

bool OpenTodoSettings(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile) {
    TodoSettingsPanel panel{layoutFile, ReadTodoSettings(layoutFile), instance, false, {}};
    return ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_TODO_SETTINGS), owner, TodoSettingsProc,
                   reinterpret_cast<LPARAM>(&panel)) == IDOK;
}

std::filesystem::path TodoModulePath(const std::filesystem::path& layoutFile) {
    return Store(layoutFile).ModuleFile(todoPluginId);
}

bool InstallTodoModule(const std::filesystem::path& layoutFile, const std::filesystem::path& source) {
    if (source.empty()) return false;
    const auto module = LoadLibraryW(source.c_str());
    if (!module) return false;
    using Load = const DeskFencesTodoPlugin* (*)();
    const auto raw = GetProcAddress(module, "DeskFencesTodoLoad");
    Load load = nullptr;
    if (raw) std::memcpy(&load, &raw, sizeof(load));
    const auto plugin = load ? load() : nullptr;
    const bool accepted = plugin && plugin->api == deskFencesTodoApi && plugin->create;
    FreeLibrary(module);
    if (!accepted) return false;
    Store store(layoutFile);
    const auto destination = store.ModuleFile(todoPluginId);
    if (destination.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(destination.parent_path(), error);
    if (error) return false;
    error.clear();
    std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, error);
    if (error) return false;
    const std::string manifest =
        "id=todo\r\nname=待办\r\ndescription=记录待办，可写回 Org 文件。\r\napi=1\r\nversion=1\r\npanel=todo\r\n";
    return store.Install(manifest, true) == InstallResult::Success;
}

bool TodoPluginAvailable(const std::filesystem::path& layoutFile) {
    Store store(layoutFile);
    if (!store.Enabled(todoPluginId)) return false;
    const auto path = store.ModuleFile(todoPluginId);
    std::error_code error;
    if (path.empty() || !std::filesystem::is_regular_file(path, error)) return false;
    const auto module = LoadLibraryW(path.c_str());
    if (!module) return false;
    using Load = const DeskFencesTodoPlugin* (*)();
    const auto raw = GetProcAddress(module, "DeskFencesTodoLoad");
    Load load = nullptr;
    if (raw) std::memcpy(&load, &raw, sizeof(load));
    const auto plugin = load ? load() : nullptr;
    const bool valid = plugin && plugin->api == deskFencesTodoApi && plugin->create;
    FreeLibrary(module);
    return valid;
}

void OpenManager(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile, SearchSource source,
                 const std::function<void()>& modulesChanged,
                 const std::function<void()>& settingsSaved,
                 const std::function<void()>& modulesReady) {
    Manager manager{instance, Store(layoutFile), layoutFile, {}, std::move(source), modulesChanged, settingsSaved,
                    modulesReady};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_PLUGIN_MANAGER), owner, ManagerProc,
                    reinterpret_cast<LPARAM>(&manager));
}
}
