#include "dialog_style.h"
#include "desktop_picker.h"
#include "desktop_picker_ids.h"
#include "desktop_catalog.h"
#include "layout.h"
#include "rule_store.h"

#include <shlobj.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>

namespace desktop {
namespace {
constexpr UINT_PTR loadTimer = 1;
constexpr std::array categories{L"", L"@folders", L"@files", L"pdf,doc,docx,xls,xlsx,ppt,pptx,txt,md",
    L"png,jpg,jpeg,gif,bmp,webp,svg", L"mp3,wav,flac,mp4,mkv,mov", L"zip,7z,rar,tar,gz", L"exe,msi,bat,cmd", L"lnk,url"};
constexpr std::array prefixes{L"", L"starts:", L"ends:", L"regex:", L"path:", L"target:"};
struct Picker {
    const RuleText& existingRule;
    std::shared_ptr<Catalog> catalog;
    PickerResult result;
    bool populated = false;
    const std::filesystem::path& layoutFile;
    const std::vector<std::wstring>& destinations;
    std::vector<SavedRule> history;
};

void LoadHistory(HWND dialog,Picker& picker) {
    picker.history = SavedRules(picker.layoutFile);
    for (const auto& saved : picker.history)
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(saved.name.c_str()));
}

bool RememberRule(Picker& picker,const RuleText& rule,const std::wstring& name = {}) {
    return picker.layoutFile.empty() || SaveRule(picker.layoutFile,rule,name);
}

void SetRule(HWND dialog,const RuleText& text) {
    const auto split=text.extensions.find(L'|');
    SetDlgItemTextW(dialog,IDC_RULE_EXTENSIONS,text.extensions.substr(0,split).c_str());
    const auto rule=ParseRule(text.extensions,text.keyword);
    SetDlgItemInt(dialog,IDC_RULE_MIN_SIZE,rule ? static_cast<UINT>(rule->minimumBytes/(1024*1024)) : 0,FALSE);
    SetDlgItemInt(dialog,IDC_RULE_DAYS,rule ? rule->recentDays : 0,FALSE);
    SendDlgItemMessageW(dialog,IDC_RULE_MATCH,CB_SETCURSEL,0,0);
    SetDlgItemTextW(dialog,IDC_RULE_KEYWORD,text.keyword.c_str());
    for(std::size_t i=1;i<prefixes.size();++i) {
        if(!text.keyword.starts_with(prefixes[i])) continue;
        SendDlgItemMessageW(dialog,IDC_RULE_MATCH,CB_SETCURSEL,i,0);
        SetDlgItemTextW(dialog,IDC_RULE_KEYWORD,text.keyword.substr(std::char_traits<wchar_t>::length(prefixes[i])).c_str());
        break;
    }
    SendDlgItemMessageW(dialog,IDC_RULE_CATEGORY,CB_SETCURSEL,0,0);
    for(std::size_t i=1;i<categories.size();++i)
        if(text.extensions.substr(0,split)==categories[i]) SendDlgItemMessageW(dialog,IDC_RULE_CATEGORY,CB_SETCURSEL,i,0);
}

struct CoFree {
    void operator()(void* value) const { CoTaskMemFree(value); }
};

void UpdateSelection(HWND dialog, const Picker& picker) {
    const auto count = SendDlgItemMessageW(dialog, IDC_DESKTOP_ITEMS, LB_GETSELCOUNT, 0, 0);
    EnableWindow(GetDlgItem(dialog, IDOK), count > 0);
    EnableWindow(GetDlgItem(dialog, IDC_SELECT_ALL), picker.populated);
    EnableWindow(GetDlgItem(dialog, IDC_RULE_PREVIEW), picker.populated);
    if (picker.populated) {
        const auto label = L"已选择 " + std::to_wstring(std::max<LRESULT>(0, count)) +
                           (picker.result.mode == files::DropMode::Reference ? L" 项，将添加引用。" :
                            picker.result.mode == files::DropMode::Folder ? L" 项，将移入围栏文件夹。" : L" 项，将在围栏中显示。") +
                           (picker.catalog->limited ? L" 桌面项目列表已截断。" : L"");
        SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, label.c_str());
    }
}

RuleText ReadRuleText(HWND dialog) {
    std::array<wchar_t, ruleTextLimit + 1> extensions{};
    std::array<wchar_t, ruleTextLimit + 1> keyword{};
    GetDlgItemTextW(dialog, IDC_RULE_EXTENSIONS, extensions.data(), static_cast<int>(extensions.size()));
    GetDlgItemTextW(dialog, IDC_RULE_KEYWORD, keyword.data(), static_cast<int>(keyword.size()));
    const auto match = SendDlgItemMessageW(dialog, IDC_RULE_MATCH, CB_GETCURSEL, 0, 0);
    const auto prefix = match >= 0 && static_cast<std::size_t>(match) < prefixes.size() && keyword[0] ? prefixes[match] : L"";
    BOOL validSize{}, validDays{};
    const auto size = GetDlgItemInt(dialog, IDC_RULE_MIN_SIZE, &validSize, FALSE);
    const auto days = GetDlgItemInt(dialog, IDC_RULE_DAYS, &validDays, FALSE);
    std::wstring filters = extensions.data();
    if (!validSize || !validDays) filters += L"|invalid";
    else {
        if (size) filters += L"|size=" + std::to_wstring(size);
        if (days) filters += L"|days=" + std::to_wstring(days);
    }
    return {std::move(filters), std::wstring(prefix) + keyword.data()};
}

std::optional<Rule> ValidateRule(HWND dialog, const RuleText& text) {
    auto rule = ParseRule(text.extensions, text.keyword);
    if (!rule) {
        SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, L"请检查扩展名、数值或正则。正则最多 128 字符，大小最多 1048576 MB、天数最多 36500。");
        return std::nullopt;
    }
    if (rule->Empty()) {
        SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, L"请输入扩展名或名称关键词。");
        return std::nullopt;
    }
    return rule;
}

void PreviewRule(HWND dialog, const Picker& picker) {
    if (!picker.populated) {
        return;
    }
    const auto rule = ValidateRule(dialog, ReadRuleText(dialog));
    if (!rule) {
        return;
    }
    const HWND list = GetDlgItem(dialog, IDC_DESKTOP_ITEMS);
    const auto count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    LRESULT first = LB_ERR;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    for (LRESULT row = 0; row < count; ++row) {
        const auto index = SendMessageW(list, LB_GETITEMDATA, row, 0);
        if (index < 0 || static_cast<std::size_t>(index) >= picker.catalog->items.size()) {
            continue;
        }
        const auto& item = picker.catalog->items[index];
        const bool match = rule->Matches(item.name, item.reference, item.file);
        SendMessageW(list, LB_SETSEL, match, row);
        if (match && first == LB_ERR) {
            first = row;
        }
    }
    if (first != LB_ERR) {
        SendMessageW(list, LB_SETCARETINDEX, first, FALSE);
        SendMessageW(list, LB_SETTOPINDEX, first, 0);
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    UpdateSelection(dialog, picker);
    if (first == LB_ERR) {
        SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, L"没有项目匹配。可修改条件后重新预览。");
    }
}

void FillList(HWND dialog, Picker& picker) {
    KillTimer(dialog, loadTimer);
    const auto& catalog = *picker.catalog;
    if (FAILED(catalog.result) && catalog.items.empty()) {
        SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, L"无法读取桌面，请关闭并重试。");
        return;
    }
    const HWND list = GetDlgItem(dialog, IDC_DESKTOP_ITEMS);
    HDC dc = GetDC(list);
    HGDIOBJ previous = nullptr;
    if (dc) {
        const auto font = reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0));
        if (font) {
            previous = SelectObject(dc, font);
        }
    }
    int extent = 0;
    for (std::size_t index = 0; index < catalog.items.size(); ++index) {
        const auto& item = catalog.items[index];
        const auto row = item.name == item.reference ? item.name : item.name + L"    " + item.reference;
        const auto slot = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        if (slot < 0) {
            break;
        }
        SendMessageW(list, LB_SETITEMDATA, slot, static_cast<LPARAM>(index));
        SIZE pixels{};
        if (dc && GetTextExtentPoint32W(dc, row.c_str(), static_cast<int>(row.size()), &pixels)) {
            extent = std::max(extent, static_cast<int>(pixels.cx) + 8);
        }
    }
    if (dc) {
        if (previous) SelectObject(dc, previous);
        ReleaseDC(list, dc);
    }
    SendMessageW(list, LB_SETHORIZONTALEXTENT, extent, 0);
    picker.populated = SendMessageW(list, LB_GETCOUNT, 0, 0) > 0;
    if (!picker.populated) {
        SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, L"桌面没有可添加的项目。");
    }
    UpdateSelection(dialog, picker);
}

INT_PTR CALLBACK PickerProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* picker = reinterpret_cast<Picker*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(picker));
        for (const auto* label : {L"普通拖动 · 显示在围栏",L"Ctrl · 添加引用（保留原文件）",L"Alt · 移入围栏文件夹"})
            SendDlgItemMessageW(dialog,IDC_TRANSFER_MODE,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        const auto mode = picker->result.mode;
        SendDlgItemMessageW(dialog,IDC_TRANSFER_MODE,CB_SETCURSEL,
            mode == files::DropMode::Reference ? 1 : mode == files::DropMode::Folder ? 2 : 0,0);
        SetDlgItemTextW(dialog,IDOK,mode == files::DropMode::Reference ? L"添加引用" :
            mode == files::DropMode::Folder ? L"移入文件夹" : L"在围栏中显示");
        SendDlgItemMessageW(dialog,IDC_RULE_NAME,EM_SETLIMITTEXT,80,0);
        SendDlgItemMessageW(dialog, IDC_RULE_EXTENSIONS, EM_SETLIMITTEXT, ruleTextLimit, 0);
        SendDlgItemMessageW(dialog, IDC_RULE_KEYWORD, EM_SETLIMITTEXT, ruleTextLimit, 0);
        const auto split = picker->existingRule.extensions.find(L'|');
        SetDlgItemTextW(dialog, IDC_RULE_EXTENSIONS, picker->existingRule.extensions.substr(0, split).c_str());
        const auto rule = ParseRule(picker->existingRule.extensions, picker->existingRule.keyword);
        SetDlgItemInt(dialog, IDC_RULE_MIN_SIZE, rule ? static_cast<UINT>(rule->minimumBytes / (1024 * 1024)) : 0, FALSE);
        SetDlgItemInt(dialog, IDC_RULE_DAYS, rule ? rule->recentDays : 0, FALSE);
        SendDlgItemMessageW(dialog, IDC_RULE_MIN_SIZE, EM_SETLIMITTEXT, 7, 0);
        SendDlgItemMessageW(dialog, IDC_RULE_DAYS, EM_SETLIMITTEXT, 5, 0);
        SetDlgItemTextW(dialog, IDC_RULE_KEYWORD, picker->existingRule.keyword.c_str());
        for (const auto* label : {L"自定义扩展名", L"文件夹", L"文件", L"文档", L"图片", L"音乐和视频", L"压缩文件", L"程序", L"快捷方式和链接"})
            SendDlgItemMessageW(dialog, IDC_RULE_CATEGORY, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog, IDC_RULE_CATEGORY, CB_SETCURSEL, 0, 0);
        for (const auto* label : {L"名称包含", L"名称开头", L"名称结尾", L"名称正则表达式", L"引用路径包含", L"快捷方式目标包含"})
            SendDlgItemMessageW(dialog, IDC_RULE_MATCH, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog, IDC_RULE_MATCH, CB_SETCURSEL, 0, 0);
        for (std::size_t i = 1; i < prefixes.size(); ++i) {
            if (!picker->existingRule.keyword.starts_with(prefixes[i])) continue;
            SendDlgItemMessageW(dialog, IDC_RULE_MATCH, CB_SETCURSEL, i, 0);
            SetDlgItemTextW(dialog, IDC_RULE_KEYWORD,
                picker->existingRule.keyword.substr(std::char_traits<wchar_t>::length(prefixes[i])).c_str());
            break;
        }
        for (std::size_t i = 1; i < categories.size(); ++i)
            if (picker->existingRule.extensions == categories[i]) SendDlgItemMessageW(dialog, IDC_RULE_CATEGORY, CB_SETCURSEL, i, 0);
        EnableWindow(GetDlgItem(dialog, IDC_RULE_DISABLE), !picker->existingRule.extensions.empty() ||
                     !picker->existingRule.keyword.empty());
        UpdateSelection(dialog, *picker);
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"选择历史规则…"));
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_SETCURSEL,0,0);
        LoadHistory(dialog,*picker);
        const auto currentRule = ParseRule(picker->existingRule.extensions,picker->existingRule.keyword);
        const bool known = std::any_of(picker->history.begin(),picker->history.end(),[picker](const auto& previous) {
            return previous.rule.extensions == picker->existingRule.extensions && previous.rule.keyword == picker->existingRule.keyword;
        });
        if(currentRule && !currentRule->Empty() && !known && RememberRule(*picker,picker->existingRule)) {
            SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_RESETCONTENT,0,0);
            SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"选择历史规则…"));
            LoadHistory(dialog,*picker);
            SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_SETCURSEL,0,0);
        }
        for (std::size_t index = 0; index < picker->history.size(); ++index) {
            const auto& saved = picker->history[index];
            if (saved.rule.extensions != picker->existingRule.extensions || saved.rule.keyword != picker->existingRule.keyword) continue;
            SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_SETCURSEL,index+1,0);
            if (saved.name.size() <= 80) SetDlgItemTextW(dialog,IDC_RULE_NAME,saved.name.c_str());
            break;
        }
        for(const auto& label:picker->destinations)
            SendDlgItemMessageW(dialog,IDC_REFERENCE_DESTINATION,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        if(picker->destinations.empty()) SendDlgItemMessageW(dialog,IDC_REFERENCE_DESTINATION,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"当前围栏"));
        SendDlgItemMessageW(dialog,IDC_REFERENCE_DESTINATION,CB_SETCURSEL,picker->result.destination,0);
        picker->catalog = StartCatalog();
        if (!picker->catalog || !SetTimer(dialog, loadTimer, 125, nullptr)) {
            SetDlgItemTextW(dialog, IDC_DESKTOP_STATUS, L"暂时无法读取桌面，请稍后重试。");
        }
        return TRUE;
    }
    auto* picker = reinterpret_cast<Picker*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!picker) {
        return FALSE;
    }
    if (message == WM_TIMER && wParam == loadTimer) {
        if (picker->catalog && picker->catalog->ready.load(std::memory_order_acquire)) {
            FillList(dialog, *picker);
        }
        return TRUE;
    }
    if (message != WM_COMMAND) {
        return FALSE;
    }
    switch (LOWORD(wParam)) {
    case IDC_TRANSFER_MODE:
        if (HIWORD(wParam) == CBN_SELCHANGE) {
            const auto index = SendDlgItemMessageW(dialog,IDC_TRANSFER_MODE,CB_GETCURSEL,0,0);
            picker->result.mode = index == 1 ? files::DropMode::Reference :
                index == 2 ? files::DropMode::Folder : files::DropMode::Desktop;
            SetDlgItemTextW(dialog,IDOK,index == 1 ? L"添加引用" : index == 2 ? L"移入文件夹" : L"在围栏中显示");
            UpdateSelection(dialog,*picker);
        }
        return TRUE;
    case IDC_RULE_HISTORY:
        if(HIWORD(wParam)==CBN_SELCHANGE) {
            const auto index=SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_GETCURSEL,0,0);
            if(index>0 && static_cast<std::size_t>(index)<=picker->history.size()) {
                const auto& saved = picker->history[index-1];
                SetRule(dialog,saved.rule);
                SetDlgItemTextW(dialog,IDC_RULE_NAME,saved.name.c_str());
            }
        }
        return TRUE;
    case IDC_RULE_RENAME: {
        const auto index = SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_GETCURSEL,0,0);
        wchar_t name[81]{};
        GetDlgItemTextW(dialog,IDC_RULE_NAME,name,81);
        if (index <= 0 || static_cast<std::size_t>(index) > picker->history.size() || !RenameRule(picker->history[index-1],name)) {
            SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"请选择历史规则，并填写不与其他规则重复的名称。");
            return TRUE;
        }
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_RESETCONTENT,0,0);
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"选择历史规则…"));
        LoadHistory(dialog,*picker);
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_SETCURSEL,0,0);
        SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"规则名称已保存。");
        return TRUE;
    }
    case IDC_RULE_DELETE: {
        const auto index = SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_GETCURSEL,0,0);
        if (index <= 0 || static_cast<std::size_t>(index) > picker->history.size()) {
            SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"请先在历史规则中选择要删除的规则。");
            return TRUE;
        }
        const auto& saved = picker->history[index - 1];
        const auto prompt = L"删除规则“" + saved.name + L"”？规则文件会移到回收站，已使用它的整理方案需要重新选择条件。";
        if (MessageBoxW(dialog, prompt.c_str(), L"删除规则", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
            return TRUE;
        if (!DeleteRule(saved)) {
            SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"无法移入回收站，规则仍保留。");
            return TRUE;
        }
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_RESETCONTENT,0,0);
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"选择历史规则…"));
        LoadHistory(dialog,*picker);
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_SETCURSEL,0,0);
        SetDlgItemTextW(dialog,IDC_RULE_NAME,L"");
        SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"规则已移到回收站。");
        return TRUE;
    }
    case IDC_REFERENCE_DESTINATION:
        if(HIWORD(wParam)==CBN_SELCHANGE) {
            const auto index=SendDlgItemMessageW(dialog,IDC_REFERENCE_DESTINATION,CB_GETCURSEL,0,0);
            if(index>=0) picker->result.destination=static_cast<std::size_t>(index);
        }
        return TRUE;
    case IDC_RULE_CATEGORY:
        if (HIWORD(wParam) == CBN_SELCHANGE) {
            const auto selected = SendDlgItemMessageW(dialog, IDC_RULE_CATEGORY, CB_GETCURSEL, 0, 0);
            if (selected >= 0 && static_cast<std::size_t>(selected) < categories.size())
                SetDlgItemTextW(dialog, IDC_RULE_EXTENSIONS, categories[selected]);
        }
        return TRUE;
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case IDC_SELECT_ALL:
        SendDlgItemMessageW(dialog, IDC_DESKTOP_ITEMS, LB_SETSEL, TRUE, -1);
        UpdateSelection(dialog, *picker);
        return TRUE;
    case IDC_RULE_PREVIEW:
        PreviewRule(dialog, *picker);
        return TRUE;
    case IDC_RULE_SAVE: {
        auto text = ReadRuleText(dialog);
        if (ValidateRule(dialog, text)) {
            wchar_t name[81]{};
            GetDlgItemTextW(dialog,IDC_RULE_NAME,name,81);
            if(!RememberRule(*picker,text,name)) {
                SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"无法保存规则。名称不能为空，也不能与已有规则重复。");
                return TRUE;
            }
            LoadHistory(dialog,*picker);
            SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"规则已保存。是否自动应用在桌面整理中设置。");
        }
        return TRUE;
    }
    case IDC_RULE_DISABLE:
        SetDlgItemTextW(dialog,IDC_RULE_EXTENSIONS,L"");
        SetDlgItemTextW(dialog,IDC_RULE_KEYWORD,L"");
        SetDlgItemTextW(dialog,IDC_RULE_NAME,L"");
        SetDlgItemInt(dialog,IDC_RULE_MIN_SIZE,0,FALSE);
        SetDlgItemInt(dialog,IDC_RULE_DAYS,0,FALSE);
        SendDlgItemMessageW(dialog,IDC_RULE_HISTORY,CB_SETCURSEL,0,0);
        SetDlgItemTextW(dialog,IDC_DESKTOP_STATUS,L"规则输入已清空。已保存的规则仍在历史中。");
        return TRUE;
    case IDC_DESKTOP_ITEMS:
        UpdateSelection(dialog, *picker);
        return TRUE;
    case IDOK: {
        const HWND list = GetDlgItem(dialog, IDC_DESKTOP_ITEMS);
        const auto count = SendMessageW(list, LB_GETCOUNT, 0, 0);
        for (LRESULT row = 0; row < count; ++row) {
            if (SendMessageW(list, LB_GETSEL, row, 0) > 0) {
                const auto index = SendMessageW(list, LB_GETITEMDATA, row, 0);
                if (index >= 0 && static_cast<std::size_t>(index) < picker->catalog->items.size()) {
                    picker->result.references.push_back(picker->catalog->items[index].reference);
                }
            }
        }
        if (!picker->result.references.empty()) {
            EndDialog(dialog, IDOK);
        }
        return TRUE;
    }
    default:
        return FALSE;
    }
}
}

PickerResult ChooseReferences(HINSTANCE instance, HWND owner, const RuleText& rule,
    const std::filesystem::path& layoutFile,const std::vector<std::wstring>& destinations,std::size_t selected,files::DropMode mode) {
    Picker picker{rule, {}, {{}, {}, selected, mode}, false, layoutFile, destinations, {}};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_DESKTOP_PICKER), owner, PickerProc,
                    reinterpret_cast<LPARAM>(&picker));
    return std::move(picker.result);
}

bool OpenReference(HWND owner, const std::wstring& path) {
    if (!std::wstring_view(path).starts_with(L"::{")) {
        return reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", path.c_str(),
                                                       nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    }
    PIDLIST_ABSOLUTE id = nullptr;
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr))) {
        return false;
    }
    std::unique_ptr<ITEMIDLIST, CoFree> owned(id);
    SHELLEXECUTEINFOW action{};
    action.cbSize = sizeof(action);
    action.fMask = SEE_MASK_IDLIST;
    action.hwnd = owner;
    action.lpIDList = id;
    action.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&action) != FALSE;
}
}
