#include "desktop_rule.h"
#include "text_match.h"

#include <algorithm>
#include <shobjidl.h>

namespace desktop {
std::optional<Rule> ParseRule(std::wstring_view extensions, std::wstring_view keyword) {
    Rule rule;
    const auto criteria = extensions.find(L'|');
    if (criteria != extensions.npos) {
        auto options = extensions.substr(criteria + 1);
        extensions = extensions.substr(0, criteria);
        while (!options.empty()) {
            const auto end = options.find(L'|');
            const auto option = options.substr(0, end);
            const bool size = option.starts_with(L"size=");
            if (!size && !option.starts_with(L"days=")) return std::nullopt;
            const auto digits = option.substr(5);
            std::uint64_t value = 0;
            if (digits.empty() || digits.size() > 10) return std::nullopt;
            for (const auto ch : digits) {
                if (ch < L'0' || ch > L'9') return std::nullopt;
                value = value * 10 + ch - L'0';
            }
            if (size) {
                if (value > 1048576) return std::nullopt;
                rule.minimumBytes = value * 1024 * 1024;
            } else {
                if (value > 36500) return std::nullopt;
                rule.recentDays = static_cast<unsigned>(value);
            }
            if (end == options.npos) break;
            options.remove_prefix(end + 1);
        }
    }
    rule.nameContains = text::Trim(keyword);
    for (const auto& [prefix, match] : {
        std::pair{L"regex:", Rule::Match::Regex}, {L"starts:", Rule::Match::Starts},
        {L"ends:", Rule::Match::Ends}, {L"path:", Rule::Match::Path}, {L"target:", Rule::Match::Target}}) {
        if (!rule.nameContains.starts_with(prefix)) continue;
        rule.match = match;
        rule.nameContains.erase(0, std::char_traits<wchar_t>::length(prefix));
        if (rule.nameContains.empty()) return std::nullopt;
        if (match == Rule::Match::Regex) {
            if (rule.nameContains.size() > 128) return std::nullopt;
            try { rule.expression.emplace(rule.nameContains, std::regex::ECMAScript | std::regex::icase); }
            catch (const std::regex_error&) { return std::nullopt; }
        }
        break;
    }
    extensions = text::Trim(extensions);
    if (extensions == L"@folders" || extensions == L"@files") {
        rule.directories = extensions == L"@folders";
        rule.files = !rule.directories;
        extensions = {};
    }
    constexpr std::wstring_view separators = L",;，；、";
    while (!extensions.empty()) {
        const auto separator = extensions.find_first_of(separators);
        auto token = text::Trim(extensions.substr(0, separator));
        if (!token.empty()) {
            if (token.starts_with(L"*.")) {
                token.remove_prefix(2);
            } else if (token.starts_with(L'.')) {
                token.remove_prefix(1);
            }
            if (token.empty() || token.starts_with(L'.') || token.ends_with(L'.') ||
                token.find(L"..") != token.npos ||
                token.find_first_of(L"\\/:*?\"<>| \t\r\n\u3000") != token.npos) {
                return std::nullopt;
            }
            std::wstring suffix = L".";
            suffix += token;
            const auto same = [&suffix](const auto& existing) { return text::EqualFolded(existing, suffix); };
            if (std::none_of(rule.suffixes.begin(), rule.suffixes.end(), same)) {
                rule.suffixes.push_back(std::move(suffix));
            }
        }
        if (separator == extensions.npos) {
            break;
        }
        extensions.remove_prefix(separator + 1);
    }
    return rule;
}

bool Rule::Matches(std::wstring_view name, std::wstring_view reference, bool file) const {
    if (minimumBytes || recentDays) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(std::wstring(reference).c_str(), GetFileExInfoStandard, &data) ||
            (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
        if (((std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow) < minimumBytes) return false;
        if (recentDays) {
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            const auto current = (std::uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime;
            const auto modified = (std::uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
            if (current > modified && current - modified > std::uint64_t(recentDays) * 86400 * 10000000) return false;
        }
    }
    if (directories || files) {
        const DWORD attributes = GetFileAttributesW(std::wstring(reference).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != directories) return false;
    }
    bool matched = false;
    switch (match) {
    case Match::Contains: matched = text::ContainsFolded(name, nameContains); break;
    case Match::Starts: matched = name.size() >= nameContains.size() && text::EqualFolded(name.substr(0, nameContains.size()), nameContains); break;
    case Match::Ends: matched = name.size() >= nameContains.size() && text::EqualFolded(name.substr(name.size() - nameContains.size()), nameContains); break;
    case Match::Path: matched = text::ContainsFolded(reference, nameContains); break;
    case Match::Target: {
        if (!file || !reference.ends_with(L".lnk")) break;
        IShellLinkW* link = nullptr;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) break;
        IPersistFile* persistence = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&persistence)))) {
            if (SUCCEEDED(persistence->Load(std::wstring(reference).c_str(), STGM_READ))) {
                std::wstring target(32768, L'\0');
                if (SUCCEEDED(link->GetPath(target.data(), static_cast<int>(target.size()), nullptr, SLGP_RAWPATH))) {
                    target.resize(std::char_traits<wchar_t>::length(target.c_str()));
                    matched = text::ContainsFolded(target, nameContains);
                }
            }
            persistence->Release();
        }
        link->Release();
        break;
    }
    case Match::Regex:
        try { matched = expression && std::regex_search(name.begin(), name.end(), *expression); }
        catch (const std::regex_error&) { matched = false; }
        break;
    }
    if (!matched) return false;
    if (suffixes.empty()) {
        return !Empty();
    }
    if (!file) {
        return false;
    }
    const auto separator = reference.find_last_of(L"\\/");
    const auto filename = separator == reference.npos ? reference : reference.substr(separator + 1);
    return std::any_of(suffixes.begin(), suffixes.end(), [filename](const auto& suffix) {
        return filename.size() > suffix.size() &&
               text::EqualFolded(filename.substr(filename.size() - suffix.size()), suffix);
    });
}
}
