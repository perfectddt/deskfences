#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <regex>
#include <cstdint>

namespace desktop {
inline constexpr std::size_t ruleTextLimit = 512;

struct RuleText {
    std::wstring extensions;
    std::wstring keyword;
};

struct Rule {
    std::vector<std::wstring> suffixes;
    std::wstring nameContains;
    std::optional<std::wregex> expression;
    enum class Match { Contains, Starts, Ends, Regex, Path, Target } match = Match::Contains;
    bool directories = false;
    bool files = false;
    std::uint64_t minimumBytes = 0;
    unsigned recentDays = 0;

    bool Empty() const { return suffixes.empty() && nameContains.empty() && !directories && !files && !minimumBytes && !recentDays; }
    bool Matches(std::wstring_view name, std::wstring_view reference, bool file) const;
};

std::optional<Rule> ParseRule(std::wstring_view extensions, std::wstring_view keyword);
}
