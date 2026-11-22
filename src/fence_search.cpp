#include "fence_search.h"
#include "text_match.h"

namespace plugins {
std::wstring_view SearchName(std::wstring_view path) {
    const auto end = path.find_last_not_of(L"\\/");
    if (end == path.npos) return path;
    const auto name = path.substr(0, end + 1);
    const auto separator = name.find_last_of(L"\\/");
    return separator == name.npos ? name : name.substr(separator + 1);
}

SearchResults FindFenceItems(const SearchSource& source, std::wstring_view query) {
    SearchResults results;
    query = text::Trim(query);
    if (query.empty()) return results;
    source([&](std::wstring_view name, std::wstring_view path, std::wstring_view fence) {
        if (!text::ContainsFolded(name, query)) return true;
        if (results.items.size() == maxSearchResults) {
            results.limited = true;
            return false;
        }
        results.items.push_back({std::wstring(name), std::wstring(path), std::wstring(fence)});
        return true;
    });
    return results;
}
}
