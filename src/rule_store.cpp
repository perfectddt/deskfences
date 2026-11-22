#include "rule_store.h"
#include "layout.h"
#include <algorithm>
#include <objbase.h>
namespace desktop {
namespace {
std::filesystem::path Folder(const std::filesystem::path& file) {
    return file.parent_path()/(file.stem().native()+L"-rules");
}
}
std::vector<SavedRule> SavedRules(const std::filesystem::path& file) {
    std::vector<SavedRule> rules;
    std::error_code error;
    std::filesystem::directory_iterator item(Folder(file),error),end;
    while (!error && item != end) {
        if (item->path().extension() == L".bin") {
            const auto state = layout::Load(item->path());
            if (state && state->size() == 1 && ParseRule(state->front().rule.extensions,state->front().rule.keyword)) {
                const auto& saved = state->front();
                const auto name = saved.appearance.name.empty()
                    ? saved.rule.extensions + L" · " + saved.rule.keyword : saved.appearance.name;
                rules.push_back({saved.rule,name,item->path()});
            }
        }
        item.increment(error);
    }
    std::sort(rules.begin(),rules.end(),[](const auto& left,const auto& right) { return left.name < right.name; });
    return rules;
}
bool RenameRule(const SavedRule& rule, const std::wstring& name) {
    auto state = layout::Load(rule.file);
    if (!state || state->size() != 1 || name.empty() || name.size() > layout::maxFenceNameLength) return false;
    state->front().appearance.name = name;
    return layout::Save(rule.file,*state);
}
bool SaveRule(const std::filesystem::path& file, const RuleText& rule, const std::wstring& name) {
    if (file.empty() || name.size() > layout::maxFenceNameLength) return false;
    for (const auto& saved : SavedRules(file)) {
        if (saved.rule.extensions == rule.extensions && saved.rule.keyword == rule.keyword)
            return name.empty() || RenameRule(saved,name);
    }
    GUID id{};
    wchar_t key[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,key,40)) return false;
    layout::FenceState saved;
    saved.bounds = {0,0,400,300};
    saved.rule = rule;
    saved.appearance.name = name;
    return layout::Save(Folder(file)/(std::wstring(key)+L".bin"),{saved});
}
}
