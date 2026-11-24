#include "organizer.h"
#include "dialog_style.h"
#include "layout.h"
#include "storage.h"
#include <algorithm>
#include <fstream>
#include <objbase.h>

namespace organizer {
namespace {
std::filesystem::path Folder(const std::filesystem::path& file) {
    return file.parent_path()/(file.stem().native()+L"-organizer");
}
std::filesystem::path OrderFile(const std::filesystem::path& layoutFile) {
    return Folder(layoutFile)/L"order.bin";
}
struct Editor {
    const std::filesystem::path& layoutFile;
    const std::vector<Destination>& destinations;
    const std::function<void()>& changed;
    const std::function<unsigned(const desktop::Catalog&)>& run;
    std::vector<desktop::SavedRule> rules;
    std::vector<Plan> plans;
    std::shared_ptr<desktop::Catalog> catalog;
    bool filling = false;
};
const wchar_t* ModeLabel(files::DropMode mode) {
    return mode == files::DropMode::Reference ? L"  · Ctrl 添加引用" :
        mode == files::DropMode::Desktop ? L"  · 显示在围栏" : L"  · Alt 移入文件夹";
}
int ModeIndex(files::DropMode mode) {
    return mode == files::DropMode::Desktop ? 0 : mode == files::DropMode::Reference ? 1 : 2;
}
files::DropMode ModeFromIndex(LRESULT index) {
    return index == 0 ? files::DropMode::Desktop : index == 1 ? files::DropMode::Reference : files::DropMode::Folder;
}
void ShowPlan(HWND dialog, Editor& editor, const Plan& plan);
bool WriteOrder(const std::filesystem::path& layoutFile, const std::vector<Plan>& plans) {
    return storage::WriteAtomically(OrderFile(layoutFile), [&](std::ostream& output) {
        for (const auto& plan : plans) {
            const auto name = plan.file.filename().wstring();
            const auto bytes = name.size() * sizeof(wchar_t);
            output.write(reinterpret_cast<const char*>(&bytes), sizeof(bytes));
            output.write(reinterpret_cast<const char*>(name.data()), static_cast<std::streamsize>(bytes));
        }
    });
}
void Refresh(HWND dialog, Editor& editor, LRESULT selected = LB_ERR) {
    editor.plans = Load(editor.layoutFile);
    editor.filling = true;
    SendDlgItemMessageW(dialog,761,LB_RESETCONTENT,0,0);
    for (const auto& plan : editor.plans) {
        const auto target = std::find_if(editor.destinations.begin(),editor.destinations.end(),
            [&](const auto& item) { return item.folder.filename() == plan.destination.filename(); });
        const auto label = (plan.included ? std::wstring(L"[桌面] ") : std::wstring(L"[    ] ")) + plan.name + L"   →   " +
            (target == editor.destinations.end() ? L"目标围栏已移除" : target->name) +
            ModeLabel(plan.mode) + (plan.automatic ? L"  · 自动" : L"");
        SendDlgItemMessageW(dialog,761,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (selected != LB_ERR && selected < static_cast<LRESULT>(editor.plans.size()))
        SendDlgItemMessageW(dialog,761,LB_SETCURSEL,selected,0);
    CheckDlgButton(dialog,769,Enabled(editor.layoutFile) ? BST_CHECKED : BST_UNCHECKED);
    editor.filling = false;
    if (selected != LB_ERR && selected < static_cast<LRESULT>(editor.plans.size()))
        ShowPlan(dialog,editor,editor.plans[static_cast<std::size_t>(selected)]);
}
void ShowPlan(HWND dialog, Editor& editor, const Plan& plan) {
    editor.filling = true;
    SetDlgItemTextW(dialog,766,plan.name.c_str());
    SendDlgItemMessageW(dialog,764,CB_SETCURSEL,plan.all ? 0 : 1,0);
    SendDlgItemMessageW(dialog,765,CB_SETCURSEL,ModeIndex(plan.mode),0);
    CheckDlgButton(dialog,774,plan.automatic ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dialog,775,plan.included ? BST_CHECKED : BST_UNCHECKED);
    for (std::size_t index = 0; index < editor.destinations.size(); ++index)
        if (editor.destinations[index].folder.filename() == plan.destination.filename())
            SendDlgItemMessageW(dialog,763,CB_SETCURSEL,index,0);
    for (std::size_t index = 0; index < editor.rules.size(); ++index) {
        const auto& rule = editor.rules[index].rule;
        const bool selected = std::any_of(plan.conditions.begin(),plan.conditions.end(),[&](const auto& condition) {
            return condition.extensions == rule.extensions && condition.keyword == rule.keyword;
        });
        SendDlgItemMessageW(dialog,762,LB_SETSEL,selected,index);
    }
    editor.filling = false;
}
bool SaveFlags(const Plan& plan) {
    auto state = layout::Load(plan.file);
    if (!state || state->empty()) return false;
    for (auto& condition : *state) {
        condition.appearance.fadeWhenIdle = plan.automatic;
        condition.appearance.expandOnHover = plan.included;
    }
    return layout::Save(plan.file,*state);
}
INT_PTR CALLBACK Proc(HWND dialog, UINT message, WPARAM wParam, LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<Editor*>(parameter);
        SetWindowLongPtrW(dialog,DWLP_USER,parameter);
        SendDlgItemMessageW(dialog,766,EM_SETLIMITTEXT,layout::maxFenceNameLength,0);
        for (const auto& rule : editor.rules)
            SendDlgItemMessageW(dialog,762,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(rule.name.c_str()));
        for (const auto& target : editor.destinations)
            SendDlgItemMessageW(dialog,763,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(target.name.c_str()));
        SendDlgItemMessageW(dialog,763,CB_SETCURSEL,0,0);
        for (const auto* label : {L"全部条件满足（与）",L"任一条件满足（或）"})
            SendDlgItemMessageW(dialog,764,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog,764,CB_SETCURSEL,0,0);
        for (const auto* label : {L"显示在围栏",L"Ctrl · 添加引用（保留原文件）",L"Alt · 移入围栏文件夹"})
            SendDlgItemMessageW(dialog,765,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog,765,CB_SETCURSEL,0,0);
        CheckDlgButton(dialog,774,BST_UNCHECKED);
        CheckDlgButton(dialog,775,BST_CHECKED);
        Refresh(dialog,editor);
        editor.catalog = desktop::StartCatalog();
        EnableWindow(GetDlgItem(dialog,771),FALSE);
        SetTimer(dialog,1,100,nullptr);
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!editor) return FALSE;
    if (message == WM_TIMER && editor->catalog && editor->catalog->ready.load(std::memory_order_acquire)) {
        KillTimer(dialog,1);
        EnableWindow(GetDlgItem(dialog,771),SUCCEEDED(editor->catalog->result) && !editor->catalog->limited);
        return TRUE;
    }
    if (message != WM_COMMAND || editor->filling) return FALSE;
    const auto command = LOWORD(wParam);
    if (command == 761 && HIWORD(wParam) == LBN_SELCHANGE) {
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        if (selected < 0 || static_cast<std::size_t>(selected) >= editor->plans.size()) return TRUE;
        ShowPlan(dialog,*editor,editor->plans[selected]);
        return TRUE;
    }
    if (command == 772 || command == 773) {
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        const auto next = command == 772 ? selected - 1 : selected + 1;
        if (selected < 0 || next < 0 || static_cast<std::size_t>(next) >= editor->plans.size()) return TRUE;
        std::swap(editor->plans[selected],editor->plans[next]);
        if (!WriteOrder(editor->layoutFile,editor->plans)) {
            SetDlgItemTextW(dialog,770,L"无法保存方案顺序。");
            Refresh(dialog,*editor,selected);
            return TRUE;
        }
        Refresh(dialog,*editor,next);
        editor->changed();
        return TRUE;
    }
    if (command == 774 || command == 775) {
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        if (selected < 0 || static_cast<std::size_t>(selected) >= editor->plans.size()) {
            CheckDlgButton(dialog,command,command == 775 ? BST_CHECKED : BST_UNCHECKED);
            SetDlgItemTextW(dialog,770,L"请先选择一个已保存的方案。");
            return TRUE;
        }
        auto& plan = editor->plans[selected];
        if (command == 774) plan.automatic = IsDlgButtonChecked(dialog,774) == BST_CHECKED;
        else plan.included = IsDlgButtonChecked(dialog,775) == BST_CHECKED;
        if (!SaveFlags(plan)) {
            Refresh(dialog,*editor,selected);
            SetDlgItemTextW(dialog,770,L"无法保存方案设置。");
            return TRUE;
        }
        Refresh(dialog,*editor,selected);
        editor->changed();
        return TRUE;
    }
    if (command == 767) {
        wchar_t name[layout::maxFenceNameLength + 1]{};
        GetDlgItemTextW(dialog,766,name,layout::maxFenceNameLength + 1);
        const auto target = SendDlgItemMessageW(dialog,763,CB_GETCURSEL,0,0);
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        const bool updating = selected >= 0 && static_cast<std::size_t>(selected) < editor->plans.size() &&
            editor->plans[selected].name == name;
        layout::State state;
        const bool all = SendDlgItemMessageW(dialog,764,CB_GETCURSEL,0,0) == 0;
        const auto mode = ModeFromIndex(SendDlgItemMessageW(dialog,765,CB_GETCURSEL,0,0));
        const bool automatic = IsDlgButtonChecked(dialog,774) == BST_CHECKED;
        const bool included = IsDlgButtonChecked(dialog,775) == BST_CHECKED;
        for (std::size_t index = 0; index < editor->rules.size(); ++index) {
            if (SendDlgItemMessageW(dialog,762,LB_GETSEL,index,0) <= 0) continue;
            layout::FenceState condition;
            condition.bounds = {0,0,400,300};
            condition.rule = editor->rules[index].rule;
            condition.appearance.name = name;
            condition.appearance.titleBold = all;
            condition.appearance.ruleMode = mode;
            condition.appearance.fadeWhenIdle = automatic;
            condition.appearance.expandOnHover = included;
            if (target >= 0 && static_cast<std::size_t>(target) < editor->destinations.size())
                condition.managedFolder = editor->destinations[target].folder.native();
            state.push_back(std::move(condition));
        }
        if (!name[0] || state.empty() || state.size() > layout::maxFences || state.front().managedFolder.empty()) {
            SetDlgItemTextW(dialog,770,L"填写方案名称，多选 1–32 条已保存规则，并选择目标围栏。");
            return TRUE;
        }
        std::filesystem::path file;
        if (updating) file = editor->plans[selected].file;
        else {
            GUID id{};
            wchar_t key[40]{};
            if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,key,40)) return TRUE;
            file = Folder(editor->layoutFile)/(std::wstring(key)+L".bin");
        }
        if (!layout::Save(file,state)) {
            SetDlgItemTextW(dialog,770,L"方案保存失败，请检查数据目录。");
            return TRUE;
        }
        if (!updating) {
            auto plans = Load(editor->layoutFile);
            const auto created = std::find_if(plans.begin(),plans.end(),[&](const auto& plan) { return plan.file == file; });
            if (created != plans.end()) {
                auto saved = std::move(*created);
                plans.erase(created);
                plans.push_back(std::move(saved));
                if (!WriteOrder(editor->layoutFile,plans)) {
                    std::error_code error;
                    std::filesystem::remove(file,error);
                    SetDlgItemTextW(dialog,770,L"方案已写入，但顺序保存失败。");
                    Refresh(dialog,*editor);
                    return TRUE;
                }
            }
        }
        Refresh(dialog,*editor);
        editor->changed();
        SetDlgItemTextW(dialog,770,L"方案已保存。勾选后加入桌面方案，上下移动决定优先级。");
        return TRUE;
    }
    if (command == 768) {
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        if (selected >= 0 && static_cast<std::size_t>(selected) < editor->plans.size()) {
            std::error_code error;
            std::filesystem::remove(editor->plans[selected].file,error);
            editor->plans.erase(editor->plans.begin()+selected);
            WriteOrder(editor->layoutFile,editor->plans);
            Refresh(dialog,*editor);
            editor->changed();
        }
        return TRUE;
    }
    if (command == 769) {
        const bool enabled = IsDlgButtonChecked(dialog,769) == BST_CHECKED;
        if (!SetEnabled(editor->layoutFile,enabled)) {
            CheckDlgButton(dialog,769,Enabled(editor->layoutFile) ? BST_CHECKED : BST_UNCHECKED);
            SetDlgItemTextW(dialog,770,L"无法保存桌面方案的自动应用设置。");
        } else editor->changed();
        return TRUE;
    }
    if (command == 771) {
        EnableWindow(GetDlgItem(dialog,771),FALSE);
        const auto count = editor->catalog ? editor->run(*editor->catalog) : 0;
        editor->catalog = desktop::StartCatalog();
        SetTimer(dialog,1,100,nullptr);
        EnableWindow(GetDlgItem(dialog,771),TRUE);
        const auto status = L"本次完成 " + std::to_wstring(count) + L" 个桌面项目。";
        SetDlgItemTextW(dialog,770,status.c_str());
        return TRUE;
    }
    if (command == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    return FALSE;
}
}
bool Plan::Matches(const desktop::Item& item) const {
    const auto matches = [&](const desktop::Rule& rule) { return rule.Matches(item.name,item.reference,item.file); };
    return !compiled.empty() && (all ? std::all_of(compiled.begin(),compiled.end(),matches)
        : std::any_of(compiled.begin(),compiled.end(),matches));
}
std::vector<Plan> Load(const std::filesystem::path& file) {
    std::vector<Plan> plans;
    std::error_code error;
    std::filesystem::directory_iterator entry(Folder(file),error),end;
    while (!error && entry != end) {
        if (entry->path().extension() == L".bin" && entry->path().filename() != L"automatic.bin" &&
            entry->path().filename() != L"order.bin") {
            const auto state = layout::Load(entry->path());
            if (state && !state->empty() && !state->front().managedFolder.empty()) {
                Plan plan;
                plan.file = entry->path();
                plan.name = state->front().appearance.name;
                plan.destination = state->front().managedFolder;
                plan.all = state->front().appearance.titleBold;
                plan.mode = state->front().appearance.ruleMode;
                if (plan.mode == files::DropMode::Folder && state->front().appearance.fullPath)
                    plan.mode = files::DropMode::Reference;
                plan.automatic = state->front().appearance.fadeWhenIdle;
                plan.included = state->front().appearance.expandOnHover;
                for (const auto& condition : *state) {
                    auto rule = desktop::ParseRule(condition.rule.extensions,condition.rule.keyword);
                    if (!rule || rule->Empty()) { plan.compiled.clear(); break; }
                    plan.conditions.push_back(condition.rule);
                    plan.compiled.push_back(std::move(*rule));
                }
                if (!plan.compiled.empty()) plans.push_back(std::move(plan));
            }
        }
        entry.increment(error);
    }
    std::vector<std::wstring> order;
    std::ifstream input(OrderFile(file),std::ios::binary);
    while (input) {
        std::size_t bytes = 0;
        input.read(reinterpret_cast<char*>(&bytes),sizeof(bytes));
        if (!input || bytes == 0 || bytes > 32767 || bytes % sizeof(wchar_t)) break;
        std::wstring name(bytes/sizeof(wchar_t),L'\0');
        input.read(reinterpret_cast<char*>(name.data()),static_cast<std::streamsize>(bytes));
        if (!input) break;
        order.push_back(std::move(name));
    }
    std::stable_sort(plans.begin(),plans.end(),[&](const auto& left,const auto& right) {
        const auto leftName = left.file.filename().wstring();
        const auto rightName = right.file.filename().wstring();
        const auto leftAt = std::find(order.begin(),order.end(),leftName);
        const auto rightAt = std::find(order.begin(),order.end(),rightName);
        if (leftAt == rightAt) return left.name < right.name;
        return leftAt < rightAt;
    });
    return plans;
}
bool Enabled(const std::filesystem::path& file) {
    std::ifstream input(Folder(file)/L"automatic.bin",std::ios::binary);
    return input.get() == '1';
}
bool SetEnabled(const std::filesystem::path& file, bool enabled) {
    return storage::WriteAtomically(Folder(file)/L"automatic.bin",[enabled](std::ostream& output) {
        output.put(enabled ? '1' : '0');
    });
}
void Open(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile,
    const std::vector<Destination>& destinations, const std::function<void()>& changed,
    const std::function<unsigned(const desktop::Catalog&)>& run) {
    Editor editor{layoutFile,destinations,changed,run,desktop::SavedRules(layoutFile),{},{},false};
    ui::ShowDialog(instance,MAKEINTRESOURCEW(760),owner,Proc,reinterpret_cast<LPARAM>(&editor));
}
}
