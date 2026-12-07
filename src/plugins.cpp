#include "dialog_style.h"
#include "plugins.h"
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

std::filesystem::path TodoModulePath() {
    wchar_t executable[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, executable, MAX_PATH)) return {};
    return std::filesystem::path(executable).parent_path() / L"DeskFences.Todo.dll";
}

void ShowLocations(HWND dialog, const Manager& manager) {
    const auto config = manager.store.ConfigDirectory();
    const auto plugins = manager.store.Root();
    const auto notes = manager.store.NotesFile();
    const auto module = TodoModulePath();
    SetDlgItemTextW(dialog, IDC_PLUGIN_CONFIG, config.empty() ? L"未设置" : config.c_str());
    SetDlgItemTextW(dialog, IDC_PLUGIN_FOLDER, plugins.empty() ? L"未设置" : plugins.c_str());
    SetDlgItemTextW(dialog, IDC_PLUGIN_NOTES, notes.empty() ? L"未设置" : notes.c_str());
    SetDlgItemTextW(dialog, IDC_PLUGIN_MODULE, module.empty() ? L"未设置" : module.c_str());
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
};

INT_PTR CALLBACK TodoSettingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* panel = reinterpret_cast<TodoSettingsPanel*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(panel));
        CheckDlgButton(dialog, IDC_TODO_ENABLE, panel->settings.enabled ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemTextW(dialog, IDC_TODO_ORG, panel->settings.orgFolder.c_str());
        SetDlgItemTextW(dialog, IDC_TODO_FILTER, panel->settings.filter.c_str());
        SetDlgItemTextW(dialog, IDC_TODO_IMAGE, panel->settings.imageFolder.c_str());
        SendDlgItemMessageW(dialog, IDC_TODO_ORG, EM_SETLIMITTEXT, MAX_PATH - 1, 0);
        SendDlgItemMessageW(dialog, IDC_TODO_FILTER, EM_SETLIMITTEXT, 240, 0);
        SendDlgItemMessageW(dialog, IDC_TODO_IMAGE, EM_SETLIMITTEXT, MAX_PATH - 1, 0);
        SetDlgItemTextW(dialog, IDC_TODO_STATUS, panel->settings.orgFolder.empty()
            ? L"本机待办保存于插件数据目录。"
            : L"Org 待办由所选文件夹读取。筛选留空表示全部。");
        return TRUE;
    }
    auto* panel = reinterpret_cast<TodoSettingsPanel*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!panel) return FALSE;
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_BROWSE) {
        if (const auto folder = BrowseOrg(dialog)) SetDlgItemTextW(dialog, IDC_TODO_ORG, folder->c_str());
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDC_TODO_BROWSE_IMAGE) {
        if (const auto folder = BrowseOrg(dialog)) SetDlgItemTextW(dialog, IDC_TODO_IMAGE, folder->c_str());
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDOK) {
        std::array<wchar_t, MAX_PATH> folder{};
        std::array<wchar_t, MAX_PATH> image{};
        std::array<wchar_t, 241> filter{};
        GetDlgItemTextW(dialog, IDC_TODO_ORG, folder.data(), static_cast<int>(folder.size()));
        GetDlgItemTextW(dialog, IDC_TODO_IMAGE, image.data(), static_cast<int>(image.size()));
        GetDlgItemTextW(dialog, IDC_TODO_FILTER, filter.data(), static_cast<int>(filter.size()));
        auto settings = panel->settings;
        settings.enabled = IsDlgButtonChecked(dialog, IDC_TODO_ENABLE) == BST_CHECKED;
        settings.orgFolder = text::Trim(std::wstring_view(folder.data()));
        settings.imageFolder = text::Trim(std::wstring_view(image.data()));
        settings.filter = std::wstring(text::Trim(std::wstring_view(filter.data())));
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
    const auto source = std::filesystem::path(filename.data());
    const auto destination = TodoModulePath();
    if (destination.empty()) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"无法确定主程序位置。");
        return;
    }
    std::error_code same;
    if (std::filesystem::equivalent(source, destination, same)) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"这个插件已经安装在主程序旁边。");
        return;
    }
    std::error_code sizeError;
    const auto sourceSize = std::filesystem::file_size(source, sizeError);
    const auto destinationSize = std::filesystem::file_size(destination, sizeError);
    if (!sizeError && sourceSize == destinationSize) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"同一份插件已经安装在主程序旁边，无需重复安装。");
        return;
    }
    const auto module = LoadLibraryW(source.c_str());
    if (!module) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"无法加载这个插件。");
        return;
    }
    using Load = const DeskFencesTodoPlugin* (*)();
    const auto raw = GetProcAddress(module, "DeskFencesTodoLoad");
    Load load = nullptr;
    if (raw) std::memcpy(&load, &raw, sizeof(load));
    const auto plugin = load ? load() : nullptr;
    const bool accepted = plugin && plugin->api == deskFencesTodoApi && plugin->create;
    FreeLibrary(module);
    if (!accepted) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS, L"这个 DLL 不是当前版本支持的待办插件。");
        return;
    }
    std::error_code exists;
    if (std::filesystem::exists(destination, exists) &&
        MessageBoxW(dialog, L"替换已安装的待办插件？待办数据会保留。", L"插件管理",
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) return;
    std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, exists);
    if (exists) {
        SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS,
            L"插件正被运行中的 DeskFences 占用。请先完全退出 DeskFences（托盘右键 → 退出），再重新打开插件管理器安装。");
        return;
    }
    if (manager.modulesChanged) manager.modulesChanged();
    ShowLocations(dialog, manager);
    SetDlgItemTextW(dialog, IDC_PLUGIN_STATUS,
        (L"待办插件已放到主程序旁边，不在上方的插件数据目录。\r\n" + destination.wstring()).c_str());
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
        if (const auto* plugin = Selected(dialog, *manager); plugin &&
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
    case IDC_PLUGIN_OPEN_MODULE:
        OpenLocation(dialog, TodoModulePath(), true);
        return TRUE;
    case IDC_PLUGIN_TODO_SETTINGS:
        if (OpenTodoSettings(manager->instance, dialog, manager->layoutFile) && manager->settingsSaved)
            manager->settingsSaved();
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

bool OpenTodoSettings(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile) {
    TodoSettingsPanel panel{layoutFile, ReadTodoSettings(layoutFile)};
    return ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_TODO_SETTINGS), owner, TodoSettingsProc,
                   reinterpret_cast<LPARAM>(&panel)) == IDOK;
}

bool TodoPluginAvailable(const std::filesystem::path& layoutFile) {
    if (!ReadTodoSettings(layoutFile).enabled) return false;
    const auto path = TodoModulePath();
    if (path.empty()) return false;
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
                 const std::function<void()>& settingsSaved) {
    Manager manager{instance, Store(layoutFile), layoutFile, {}, std::move(source), modulesChanged, settingsSaved};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_PLUGIN_MANAGER), owner, ManagerProc,
                    reinterpret_cast<LPARAM>(&manager));
}
}
