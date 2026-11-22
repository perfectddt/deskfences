#pragma once
#include "desktop_rule.h"
#include <filesystem>
#include <vector>
namespace desktop {
struct SavedRule { RuleText rule; std::wstring name; std::filesystem::path file; };
std::vector<SavedRule> SavedRules(const std::filesystem::path& layoutFile);
bool SaveRule(const std::filesystem::path& layoutFile, const RuleText& rule, const std::wstring& name);
bool RenameRule(const SavedRule& rule, const std::wstring& name);
}
