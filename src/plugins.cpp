#include "dialog_style.h"
#include "plugins.h"
#include "desktop_picker.h"
#include "plugin_store.h"
#include "plugins_ids.h"
#include "text_match.h"

#include <commdlg.h>

#include <array>
#include <utility>

namespace plugins {
namespace {
struct Manager {
    HINSTANCE instance;
    Store store;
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
    default:
        return FALSE;
    }
}
}

void OpenManager(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile, SearchSource source) {
    Manager manager{instance, Store(layoutFile), {}, std::move(source)};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_PLUGIN_MANAGER), owner, ManagerProc,
                    reinterpret_cast<LPARAM>(&manager));
}
}
