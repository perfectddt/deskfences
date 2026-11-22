#include "appearance_templates.h"
#include "dialog_style.h"
#include "text_match.h"
#include <algorithm>
#include <objbase.h>

namespace presets {
namespace {
std::filesystem::path Folder(const std::filesystem::path& file) {
    return file.parent_path()/(file.stem().native()+L"-appearance-templates");
}
struct Editor {
    const std::filesystem::path& layoutFile;
    const layout::Appearance& current;
    const std::function<bool(layout::Appearance)>& apply;
    std::vector<Template> templates;
};
void Refresh(HWND dialog,Editor& editor) {
    editor.templates = Load(editor.layoutFile);
    SendDlgItemMessageW(dialog,831,LB_RESETCONTENT,0,0);
    for (const auto& item : editor.templates)
        SendDlgItemMessageW(dialog,831,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));
    SendDlgItemMessageW(dialog,831,LB_SETCURSEL,0,0);
}
INT_PTR CALLBACK Proc(HWND dialog,UINT message,WPARAM wParam,LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<Editor*>(parameter);
        SetWindowLongPtrW(dialog,DWLP_USER,parameter);
        SendDlgItemMessageW(dialog,832,EM_SETLIMITTEXT,layout::maxFenceNameLength,0);
        Refresh(dialog,editor);
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!editor || message != WM_COMMAND) return FALSE;
    const auto command = LOWORD(wParam);
    if (command == 833) {
        wchar_t name[layout::maxFenceNameLength+1]{};
        GetDlgItemTextW(dialog,832,name,static_cast<int>(std::size(name)));
        if (!Save(editor->layoutFile,name,editor->current)) SetDlgItemTextW(dialog,835,L"请填写模板名称，并检查数据目录是否可写。");
        else { Refresh(dialog,*editor); SetDlgItemTextW(dialog,835,L"当前围栏样式已保存为模板。"); }
        return TRUE;
    }
    if (command == 831 && HIWORD(wParam) == LBN_SELCHANGE) {
        const auto index = SendDlgItemMessageW(dialog,831,LB_GETCURSEL,0,0);
        if (index >= 0 && static_cast<std::size_t>(index) < editor->templates.size())
            SetDlgItemTextW(dialog,832,editor->templates[index].file.empty() ? L"" : editor->templates[index].name.c_str());
        return TRUE;
    }
    if (command == IDOK || command == 834) {
        const auto index = SendDlgItemMessageW(dialog,831,LB_GETCURSEL,0,0);
        if (index < 0 || static_cast<std::size_t>(index) >= editor->templates.size()) return TRUE;
        const auto& item = editor->templates[index];
        if (command == 834) {
            if (item.file.empty()) { SetDlgItemTextW(dialog,835,L"内置初始样式可以随时调用。"); return TRUE; }
            std::error_code error;
            std::filesystem::remove(item.file,error);
            Refresh(dialog,*editor);
            SetDlgItemTextW(dialog,835,error ? L"删除失败，请检查文件权限。" : L"模板已删除。");
        } else {
            auto style = item.style;
            style.name = editor->current.name;
            style.ruleReference = editor->current.ruleReference;
            style.locked = editor->current.locked;
            SetDlgItemTextW(dialog,835,editor->apply(std::move(style)) ? L"样式已应用到当前围栏。" : L"应用失败，原样式已保留。");
        }
        return TRUE;
    }
    if (command == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    return FALSE;
}
}
std::vector<Template> Load(const std::filesystem::path& file) {
    std::vector<Template> result{{L"DeskBox 初始样式",layout::DeskBoxAppearance(),{}}};
    std::error_code error;
    std::filesystem::directory_iterator entry(Folder(file),error),end;
    while (!error && entry != end) {
        if (entry->path().extension() == L".bin") {
            if (const auto saved = layout::Load(entry->path()); saved && saved->size() == 1)
                result.push_back({saved->front().appearance.name,saved->front().appearance,entry->path()});
        }
        entry.increment(error);
    }
    std::sort(result.begin()+1,result.end(),[](const auto& left,const auto& right) { return left.name < right.name; });
    return result;
}
bool Save(const std::filesystem::path& file,std::wstring name,const layout::Appearance& style) {
    name = text::Trim(name);
    if (name.empty() || name.size() > layout::maxFenceNameLength) return false;
    auto path = std::filesystem::path{};
    for (const auto& item : Load(file)) if (item.name == name) {
        if (item.file.empty()) return false;
        path = item.file;
    }
    if (path.empty()) {
        GUID id{};
        wchar_t key[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,key,40)) return false;
        path = Folder(file)/(std::wstring(key)+L".bin");
    }
    layout::FenceState state;
    state.bounds = {0,0,400,300};
    state.appearance = style;
    state.appearance.name = std::move(name);
    return layout::Save(path,{state});
}
void Open(HINSTANCE instance,HWND owner,const std::filesystem::path& file,
    const layout::Appearance& current,const std::function<bool(layout::Appearance)>& apply) {
    Editor editor{file,current,apply,{}};
    ui::ShowDialog(instance,MAKEINTRESOURCEW(830),owner,Proc,reinterpret_cast<LPARAM>(&editor));
}
}
