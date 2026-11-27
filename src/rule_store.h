#pragma once
#include "desktop_rule.h"
#include <filesystem>
#include <vector>
namespace desktop {
struct SavedRule { RuleText rule; std::wstring name; std::filesystem::path file; };
std::vector<SavedRule> SavedRules(const std::filesystem::path& layoutFile);
// Name must be unique among saved rules. An empty name keeps the existing name when
// the same conditions are saved again, and is rejected for a new rule.
bool SaveRule(const std::filesystem::path& layoutFile, const RuleText& rule, const std::wstring& name);
bool RenameRule(const SavedRule& rule, const std::wstring& name);
// Moves the rule file to the recycle bin. The caller shows the failure when it returns false.
bool DeleteRule(const SavedRule& rule);
}
