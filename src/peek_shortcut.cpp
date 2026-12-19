#include "dialog_style.h"
#include "peek_shortcut.h"
#include "peek_shortcut_ids.h"
#include "storage.h"

#include <array>
#include <string>

namespace peek {
namespace {
constexpr int firstId = 125;
constexpr int secondId = 126;
constexpr UINT primaryModifiers = MOD_CONTROL | MOD_ALT;
constexpr UINT allModifiers = primaryModifiers | MOD_SHIFT;
constexpr DWORD signature = 0x31484B50; // PKH1
constexpr wchar_t startupKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t startupValue[] = L"DeskFences";

std::wstring StartupCommand() {
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return {};
    path.resize(length);
    return L"\"" + path + L"\"";
}

bool StartupEnabled() {
    const auto command = StartupCommand();
    if (command.empty()) return false;
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, startupKey, startupValue, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS ||
        bytes < sizeof(wchar_t) || bytes > 65536) return false;
    // The size query counts a spare null the read does not write. Leaving it in the
    // string makes a value we just saved look different, and the switch snaps back off.
    std::wstring stored(bytes / sizeof(wchar_t) + 1, L'\0');
    DWORD capacity = static_cast<DWORD>(stored.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, startupKey, startupValue, RRF_RT_REG_SZ, nullptr,
            stored.data(), &capacity) != ERROR_SUCCESS || capacity % sizeof(wchar_t)) return false;
    stored.resize(capacity / sizeof(wchar_t));
    while (!stored.empty() && stored.back() == L'\0') stored.pop_back();
    return stored == command;
}

bool SetStartup(bool enabled) {
    if (!enabled) {
        const auto removed = RegDeleteKeyValueW(HKEY_CURRENT_USER, startupKey, startupValue);
        return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND;
    }
    const auto command = StartupCommand();
    if (command.empty()) return false;
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, startupKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    const auto written = RegSetValueExW(key, startupValue, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(command.c_str()), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return written == ERROR_SUCCESS;
}

bool Valid(Shortcut shortcut) {
    if ((shortcut.modifiers & ~allModifiers) || !(shortcut.modifiers & primaryModifiers)) return false;
    if ((shortcut.modifiers & primaryModifiers) == MOD_ALT &&
        (shortcut.key == VK_F4 || shortcut.key == VK_SPACE)) return false;
    return shortcut.key == VK_SPACE || (shortcut.key >= 'A' && shortcut.key <= 'Z') ||
           (shortcut.key >= '0' && shortcut.key <= '9') || (shortcut.key >= VK_F1 && shortcut.key <= VK_F11);
}

std::filesystem::path SettingsFile(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-peek.bin");
}

Shortcut Load(const std::filesystem::path& layoutFile) {
    if (layoutFile.empty()) return {};
    std::ifstream input(SettingsFile(layoutFile), std::ios::binary);
    std::array<DWORD, 3> record{};
    if (!input.read(reinterpret_cast<char*>(record.data()), sizeof(record)) || record[0] != signature ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) return {};
    const Shortcut shortcut{static_cast<UINT>(record[1]), static_cast<UINT>(record[2])};
    return Valid(shortcut) ? shortcut : Shortcut{};
}

bool Save(const std::filesystem::path& layoutFile, Shortcut shortcut) {
    if (layoutFile.empty()) return false;
    return storage::WriteAtomically(SettingsFile(layoutFile), [shortcut](std::ostream& output) {
        const std::array<DWORD, 3> record{signature, shortcut.modifiers, shortcut.key};
        output.write(reinterpret_cast<const char*>(record.data()), sizeof(record));
    });
}

bool Register(int id, Shortcut shortcut) {
    return RegisterHotKey(nullptr, id, shortcut.modifiers | MOD_NOREPEAT, shortcut.key) != FALSE;
}

std::wstring KeyLabel(UINT key) {
    if (key == VK_SPACE) return L"空格";
    if (key >= VK_F1 && key <= VK_F11) return L"F" + std::to_wstring(key - VK_F1 + 1);
    return std::wstring(1, static_cast<wchar_t>(key));
}

constexpr std::array modifierControls{IDC_PEEK_CTRL, IDC_PEEK_ALT, IDC_PEEK_SHIFT};
constexpr std::array<UINT, 3> modifiers{MOD_CONTROL, MOD_ALT, MOD_SHIFT};

void ShowSummary(HWND dialog,Shortcut shortcut) {
    std::wstring summary=L"Peek 组合键 ";
    if (shortcut.modifiers & MOD_CONTROL) summary+=L"Ctrl + ";
    if (shortcut.modifiers & MOD_ALT) summary+=L"Alt + ";
    if (shortcut.modifiers & MOD_SHIFT) summary+=L"Shift + ";
    summary+=KeyLabel(shortcut.key);
    SetDlgItemTextW(dialog,IDC_PEEK_SUMMARY,summary.c_str());
}
Shortcut ReadChoice(HWND dialog) {
    Shortcut choice{0,0};
    for (std::size_t index=0; index<modifiers.size(); ++index)
        if (IsDlgButtonChecked(dialog,modifierControls[index]) == BST_CHECKED) choice.modifiers|=modifiers[index];
    const auto selected=SendDlgItemMessageW(dialog,IDC_PEEK_KEY,CB_GETCURSEL,0,0);
    if (selected >= 0) choice.key=static_cast<UINT>(SendDlgItemMessageW(dialog,IDC_PEEK_KEY,CB_GETITEMDATA,selected,0));
    return choice;
}
void ShowChoice(HWND dialog, Shortcut shortcut) {
    for (std::size_t index = 0; index < modifiers.size(); ++index) {
        CheckDlgButton(dialog, modifierControls[index],
                       shortcut.modifiers & modifiers[index] ? BST_CHECKED : BST_UNCHECKED);
    }
    const HWND keys = GetDlgItem(dialog, IDC_PEEK_KEY);
    const auto count = SendMessageW(keys, CB_GETCOUNT, 0, 0);
    for (LRESULT index = 0; index < count; ++index) {
        if (SendMessageW(keys, CB_GETITEMDATA, index, 0) == shortcut.key) {
            SendMessageW(keys, CB_SETCURSEL, index, 0);
            break;
        }
    }
    ShowSummary(dialog,shortcut);
}

void AddKey(HWND keys, UINT key) {
    const auto label = KeyLabel(key);
    const auto index = SendMessageW(keys, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    if (index >= 0) SendMessageW(keys, CB_SETITEMDATA, index, key);
}

struct Editor {
    Binding& binding;
    const std::filesystem::path& layoutFile;
};

INT_PTR CALLBACK ShortcutProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<Editor*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        const HWND keys = GetDlgItem(dialog, IDC_PEEK_KEY);
        AddKey(keys, VK_SPACE);
        for (UINT key = 'A'; key <= 'Z'; ++key) AddKey(keys, key);
        for (UINT key = '0'; key <= '9'; ++key) AddKey(keys, key);
        for (UINT key = VK_F1; key <= VK_F11; ++key) AddKey(keys, key);
        ShowChoice(dialog, editor.binding.Current());
        CheckDlgButton(dialog, IDC_STARTUP, StartupEnabled() ? BST_CHECKED : BST_UNCHECKED);
        if (!editor.binding.Registered()) {
            SetDlgItemTextW(dialog, IDC_PEEK_STATUS, L"Peek 快捷唤起组合键已被占用或不可用，请更换组合。");
        }
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!editor || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDC_PEEK_CTRL || LOWORD(wParam) == IDC_PEEK_ALT ||
        LOWORD(wParam) == IDC_PEEK_SHIFT || LOWORD(wParam) == IDC_PEEK_KEY) {
        ShowSummary(dialog,ReadChoice(dialog));
        SetDlgItemTextW(dialog,IDC_PEEK_STATUS,L"点击应用以保存新的 Peek 快捷唤起组合。");
        return TRUE;
    }
    switch (LOWORD(wParam)) {
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case IDC_PEEK_RESET:
        ShowChoice(dialog, {});
        SetDlgItemTextW(dialog, IDC_PEEK_STATUS, L"已选择默认组合，点击应用保存。");
        return TRUE;
    case IDOK: {
        const auto choice=ReadChoice(dialog);
        switch (editor->binding.Apply(choice, editor->layoutFile)) {
        case ApplyResult::Saved:
            if (!SetStartup(IsDlgButtonChecked(dialog, IDC_STARTUP) == BST_CHECKED)) {
                SetDlgItemTextW(dialog, IDC_PEEK_STATUS, L"快捷键已保存，但开机启动未能写入，请重试。");
                break;
            }
            EndDialog(dialog, IDOK);
            break;
        case ApplyResult::Invalid:
            SetDlgItemTextW(dialog, IDC_PEEK_STATUS, L"请选择有效组合，Alt+F4 和 Alt+空格为系统快捷键。");
            break;
        case ApplyResult::Unavailable:
            SetDlgItemTextW(dialog, IDC_PEEK_STATUS, L"该快捷键已被占用或不可用，请换一个组合。");
            break;
        case ApplyResult::WriteFailed:
            SetDlgItemTextW(dialog, IDC_PEEK_STATUS, L"无法保存设置，原快捷键已保留。");
            break;
        }
        return TRUE;
    }
    default:
        return FALSE;
    }
}
}

Binding::~Binding() {
    if (Registered()) UnregisterHotKey(nullptr, id_);
}

void Binding::Start(const std::filesystem::path& layoutFile) {
    shortcut_ = Load(layoutFile);
    if (Register(firstId, shortcut_)) id_ = firstId;
}

ApplyResult Binding::Apply(Shortcut choice, const std::filesystem::path& layoutFile) {
    if (!Valid(choice)) return ApplyResult::Invalid;
    if (Registered() && choice == shortcut_) return ApplyResult::Saved;
    const int nextId = id_ == firstId ? secondId : firstId;
    if (!Register(nextId, choice)) return ApplyResult::Unavailable;
    if (!Save(layoutFile, choice)) {
        UnregisterHotKey(nullptr, nextId);
        return ApplyResult::WriteFailed;
    }
    if (Registered()) UnregisterHotKey(nullptr, id_);
    shortcut_ = choice;
    id_ = nextId;
    return ApplyResult::Saved;
}

bool Binding::Matches(const MSG& message) const {
    return Registered() && !message.hwnd && message.message == WM_HOTKEY &&
           message.wParam == static_cast<WPARAM>(id_) && HIWORD(message.lParam) == shortcut_.key &&
           (LOWORD(message.lParam) & allModifiers) == shortcut_.modifiers;
}

std::wstring MenuLabel(const Binding& binding) {
    if (!binding.Registered()) return L"Peek（快捷键不可用）";
    const auto shortcut = binding.Current();
    std::wstring label = L"Peek (";
    if (shortcut.modifiers & MOD_CONTROL) label += L"Ctrl+";
    if (shortcut.modifiers & MOD_ALT) label += L"Alt+";
    if (shortcut.modifiers & MOD_SHIFT) label += L"Shift+";
    return label + KeyLabel(shortcut.key) + L")";
}

bool EditShortcut(HINSTANCE instance, HWND owner, Binding& binding, const std::filesystem::path& layoutFile) {
    Editor editor{binding, layoutFile};
    return ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_PEEK_SHORTCUT), owner, ShortcutProc,
                           reinterpret_cast<LPARAM>(&editor)) == IDOK;
}
}
