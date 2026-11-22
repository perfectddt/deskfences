#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace plugins {
// The visitor returns false when enough matches have been found.
using SearchVisitor = std::function<bool(std::wstring_view name, std::wstring_view path, std::wstring_view fence)>;
using SearchSource = std::function<void(const SearchVisitor&)>;

inline constexpr std::size_t maxSearchResults = 200;
inline constexpr int maxSearchQuery = 256;

struct SearchResult {
    std::wstring name;
    std::wstring path;
    std::wstring fence;
};

struct SearchResults {
    std::vector<SearchResult> items;
    bool limited = false;
};

std::wstring_view SearchName(std::wstring_view path);
SearchResults FindFenceItems(const SearchSource& source, std::wstring_view query);
}
