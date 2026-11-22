#include "organizer.h"
#include "dialog_style.h"
#include "layout.h"
#include "storage.h"
#include <algorithm>
#include <objbase.h>

namespace organizer {
namespace {
std::filesystem::path Folder(const std::filesystem::path& file) {
    return file.parent_path()/(file.stem().native()+L"-organizer");
}
struct Editor {
    const std::filesystem::path& layoutFile;
    const std::vector<Destination>& destinations;
    const std::function<void()>& changed;
    const std::function<unsigned(const desktop::Catalog&)>& run;
    std::vector<desktop::SavedRule> rules;
    std::vector<Plan> plans;
    std::shared_ptr<desktop::Catalog> catalog;
};
void Refresh(HWND dialog, Editor& editor) {
    editor.plans = Load(editor.layoutFile);
    SendDlgItemMessageW(dialog,761,LB_RESETCONTENT,0,0);
    for (const auto& plan : editor.plans) {
        const auto target = std::find_if(editor.destinations.begin(),editor.destinations.end(),
            [&](const auto& item) { return item.folder.filename() == plan.destination.filename(); });
        const auto label = plan.name + L"   →   " + (target == editor.destinations.end() ? L"目标围栏已移除" : target->name) +
            (plan.reference ? L"  · 引用" : L"  · 移动");
        SendDlgItemMessageW(dialog,761,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
}
INT_PTR CALLBACK Proc(HWND dialog, UINT message, WPARAM wParam, LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<Editor*>(parameter);
        SetWindowLongPtrW(dialog,DWLP_USER,parameter);
        SendDlgItemMessageW(dialog,766,EM_SETLIMITTEXT,80,0);
        for (const auto& rule : editor.rules)
            SendDlgItemMessageW(dialog,762,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(rule.name.c_str()));
        for (const auto& target : editor.destinations)
            SendDlgItemMessageW(dialog,763,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(target.name.c_str()));
        SendDlgItemMessageW(dialog,763,CB_SETCURSEL,0,0);
        for (const auto* label : {L"全部条件满足（与）",L"任一条件满足（或）"})
            SendDlgItemMessageW(dialog,764,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog,764,CB_SETCURSEL,0,0);
        for (const auto* label : {L"移动文件到围栏",L"添加引用，保留原文件"})
            SendDlgItemMessageW(dialog,765,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog,765,CB_SETCURSEL,0,0);
        CheckDlgButton(dialog,769,Enabled(editor.layoutFile) ? BST_CHECKED : BST_UNCHECKED);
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
    if (message != WM_COMMAND) return FALSE;
    const auto command = LOWORD(wParam);
    if (command == 761 && HIWORD(wParam) == LBN_SELCHANGE) {
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        if (selected < 0 || static_cast<std::size_t>(selected) >= editor->plans.size()) return TRUE;
        const auto& plan = editor->plans[selected];
        SetDlgItemTextW(dialog,766,plan.name.c_str());
        SendDlgItemMessageW(dialog,764,CB_SETCURSEL,plan.all ? 0 : 1,0);
        SendDlgItemMessageW(dialog,765,CB_SETCURSEL,plan.reference ? 1 : 0,0);
        for (std::size_t index = 0; index < editor->destinations.size(); ++index)
            if (editor->destinations[index].folder.filename() == plan.destination.filename())
                SendDlgItemMessageW(dialog,763,CB_SETCURSEL,index,0);
        for (std::size_t index = 0; index < editor->rules.size(); ++index) {
            const auto& rule = editor->rules[index].rule;
            const bool selected = std::any_of(plan.conditions.begin(),plan.conditions.end(),[&](const auto& condition) {
                return condition.extensions == rule.extensions && condition.keyword == rule.keyword;
            });
            SendDlgItemMessageW(dialog,762,LB_SETSEL,selected,index);
        }
        return TRUE;
    }
    if (command == 767) {
        wchar_t name[81]{};
        GetDlgItemTextW(dialog,766,name,81);
        const auto target = SendDlgItemMessageW(dialog,763,CB_GETCURSEL,0,0);
        layout::State state;
        for (std::size_t index = 0; index < editor->rules.size(); ++index) {
            if (SendDlgItemMessageW(dialog,762,LB_GETSEL,index,0) <= 0) continue;
            layout::FenceState condition;
            condition.bounds = {0,0,400,300};
            condition.rule = editor->rules[index].rule;
            condition.appearance.name = name;
            condition.appearance.titleBold = SendDlgItemMessageW(dialog,764,CB_GETCURSEL,0,0) == 0;
            condition.appearance.fullPath = SendDlgItemMessageW(dialog,765,CB_GETCURSEL,0,0) == 1;
            if (target >= 0 && static_cast<std::size_t>(target) < editor->destinations.size())
                condition.managedFolder = editor->destinations[target].folder.native();
            state.push_back(std::move(condition));
        }
        if (!name[0] || state.empty() || state.size() > layout::maxFences || state.front().managedFolder.empty()) {
            SetDlgItemTextW(dialog,770,L"填写方案名称，多选 1–32 条命名规则，并选择目标围栏。");
            return TRUE;
        }
        GUID id{};
        wchar_t key[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,key,40)) return TRUE;
        const auto existing = std::find_if(editor->plans.begin(),editor->plans.end(),
            [&](const auto& plan) { return plan.name == name; });
        const auto file = existing == editor->plans.end() ? Folder(editor->layoutFile)/(std::wstring(key)+L".bin") : existing->file;
        if (!layout::Save(file,state)) {
            SetDlgItemTextW(dialog,770,L"方案保存失败，请检查数据目录。");
            return TRUE;
        }
        Refresh(dialog,*editor);
        editor->changed();
        SetDlgItemTextW(dialog,770,L"方案已保存。可立即执行，也可开启新桌面项目自动整理。");
        return TRUE;
    }
    if (command == 768) {
        const auto selected = SendDlgItemMessageW(dialog,761,LB_GETCURSEL,0,0);
        if (selected >= 0 && static_cast<std::size_t>(selected) < editor->plans.size()) {
            std::error_code error;
            std::filesystem::remove(editor->plans[selected].file,error);
            Refresh(dialog,*editor);
            editor->changed();
        }
        return TRUE;
    }
    if (command == 769) {
        const bool enabled = IsDlgButtonChecked(dialog,769) == BST_CHECKED;
        if (!storage::WriteAtomically(Folder(editor->layoutFile)/L"automatic.bin",[enabled](std::ostream& output) { output.put(enabled ? '1' : '0'); })) {
            CheckDlgButton(dialog,769,Enabled(editor->layoutFile) ? BST_CHECKED : BST_UNCHECKED);
            SetDlgItemTextW(dialog,770,L"无法保存自动整理设置。");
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
        if (entry->path().extension() == L".bin" && entry->path().filename() != L"automatic.bin") {
            const auto state = layout::Load(entry->path());
            if (state && !state->empty() && !state->front().managedFolder.empty()) {
                Plan plan;
                plan.file = entry->path();
                plan.name = state->front().appearance.name;
                plan.destination = state->front().managedFolder;
                plan.all = state->front().appearance.titleBold;
                plan.reference = state->front().appearance.fullPath;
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
    std::sort(plans.begin(),plans.end(),[](const auto& left,const auto& right) { return left.name < right.name; });
    return plans;
}
bool Enabled(const std::filesystem::path& file) {
    std::ifstream input(Folder(file)/L"automatic.bin",std::ios::binary);
    return input.get() == '1';
}
void Open(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile,
    const std::vector<Destination>& destinations, const std::function<void()>& changed,
    const std::function<unsigned(const desktop::Catalog&)>& run) {
    Editor editor{layoutFile,destinations,changed,run,desktop::SavedRules(layoutFile),{},{}};
    ui::ShowDialog(instance,MAKEINTRESOURCEW(760),owner,Proc,reinterpret_cast<LPARAM>(&editor));
}
}
