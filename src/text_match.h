#pragma once

#include <windows.h>

#include <string_view>

namespace text {
inline std::wstring_view Trim(std::wstring_view value) {
    constexpr std::wstring_view whitespace = L" \t\r\n\u3000";
    const auto start = value.find_first_not_of(whitespace);
    if (start == value.npos) return {};
    return value.substr(start, value.find_last_not_of(whitespace) - start + 1);
}

inline bool EqualFolded(std::wstring_view left, std::wstring_view right) {
    return left.size() == right.size() &&
           CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
                                right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

inline bool ContainsFolded(std::wstring_view value, std::wstring_view needle) {
    if (needle.empty()) return true;
    for (std::size_t i = 0; i + needle.size() <= value.size(); ++i) {
        if (EqualFolded(value.substr(i, needle.size()), needle)) return true;
    }
    return false;
}
}
