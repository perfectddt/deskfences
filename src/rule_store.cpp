#include "rule_store.h"
#include "layout.h"
#include "text_match.h"
#include <algorithm>
#include <cwctype>
#include <objbase.h>
#include <shellapi.h>
namespace desktop {
namespace {
std::filesystem::path Folder(const std::filesystem::path& file) {
    return file.parent_path()/(file.stem().native()+L"-rules");
}
std::filesystem::path LayoutOf(const std::filesystem::path& ruleFile) {
    auto stem = ruleFile.parent_path().stem().native();
    constexpr std::wstring_view suffix = L"-rules";
    if (stem.size() <= suffix.size() || stem.compare(stem.size() - suffix.size(), suffix.size(), suffix) != 0)
        return {};
    stem.erase(stem.size() - suffix.size());
    return ruleFile.parent_path().parent_path()/(stem + ruleFile.extension().native());
}
std::wstring Folded(std::wstring_view text) {
    std::wstring folded(text);
    for (auto& character : folded) character = static_cast<wchar_t>(std::towlower(character));
    return folded;
}
bool SameName(std::wstring_view left, std::wstring_view right) {
    return Folded(left) == Folded(right);
}
bool NameTaken(const std::filesystem::path& layoutFile, std::wstring_view name,
               const std::filesystem::path& except = {}) {
    if (name.empty()) return false;
    const auto rules = SavedRules(layoutFile);
    return std::any_of(rules.begin(), rules.end(), [&](const auto& saved) {
        return saved.file != except && SameName(saved.name, name);
    });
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
    const auto clean = std::wstring(text::Trim(name));
    auto state = layout::Load(rule.file);
    const auto layout = LayoutOf(rule.file);
    if (!state || state->size() != 1 || layout.empty() || clean.empty() ||
        clean.size() > layout::maxFenceNameLength || NameTaken(layout, clean, rule.file)) return false;
    if (rule.name == clean) return true;
    state->front().appearance.name = clean;
    return layout::Save(rule.file,*state);
}
bool DeleteRule(const SavedRule& rule) {
    if (rule.file.empty()) return false;
    std::error_code error;
    if (!std::filesystem::is_regular_file(rule.file, error) || error) return false;
    auto path = rule.file.wstring();
    path.push_back(L'\0');
    SHFILEOPSTRUCTW operation{};
    operation.wFunc = FO_DELETE;
    operation.pFrom = path.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return SHFileOperationW(&operation) == 0 && !operation.fAnyOperationsAborted;
}
bool SaveRule(const std::filesystem::path& file, const RuleText& rule, const std::wstring& name) {
    const auto clean = std::wstring(text::Trim(name));
    if (file.empty() || clean.size() > layout::maxFenceNameLength) return false;
    for (const auto& saved : SavedRules(file)) {
        if (saved.rule.extensions == rule.extensions && saved.rule.keyword == rule.keyword) {
            if (clean.empty() || clean == saved.name) return true;
            return RenameRule(saved, clean);
        }
    }
    if (clean.empty() || NameTaken(file, clean)) return false;
    GUID id{};
    wchar_t key[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,key,40)) return false;
    layout::FenceState saved;
    saved.bounds = {0,0,400,300};
    saved.rule = rule;
    saved.appearance.name = clean;
    return layout::Save(Folder(file)/(std::wstring(key)+L".bin"),{saved});
}
}
