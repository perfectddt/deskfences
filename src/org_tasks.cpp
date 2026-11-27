#include "org_tasks.h"
#include "text_match.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>

namespace orgtasks {
namespace {
constexpr std::size_t maxFiles = 200;
constexpr std::size_t maxItems = 300;
constexpr std::uintmax_t maxBytes = 512 * 1024;
constexpr int maxDepth = 6;

std::wstring Today() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t text[16]{};
    swprintf_s(text, L"%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
    return text;
}

std::optional<std::wstring> FromUtf8(std::string_view value) {
    if (value.empty()) return std::wstring();
    const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                             static_cast<int>(value.size()), nullptr, 0);
    if (written <= 0) return std::nullopt;
    std::wstring out(written, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), out.data(), written)) return std::nullopt;
    return out;
}

bool DoneStatus(std::wstring_view status) {
    return text::EqualFolded(status, L"DONE") || text::EqualFolded(status, L"CNCL");
}

std::wstring DateIn(std::wstring_view line) {
    const auto start = line.find(L'<');
    if (start == line.npos || start + 10 >= line.size()) return {};
    const auto date = line.substr(start + 1, 10);
    for (std::size_t index = 0; index < date.size(); ++index) {
        const bool digit = date[index] >= L'0' && date[index] <= L'9';
        if ((index == 4 || index == 7) ? date[index] != L'-' : !digit) return {};
    }
    return std::wstring(date);
}

struct Query {
    std::wstring status;
    wchar_t priority = 0;
    std::wstring tag;
    std::wstring file;
    bool today = false;
    std::vector<std::wstring> words;
    std::vector<std::wstring> excluded;
};

Query ParseQuery(std::wstring_view filter) {
    Query query;
    while (!filter.empty()) {
        const auto start = filter.find_first_not_of(L" \t");
        if (start == filter.npos) break;
        filter.remove_prefix(start);
        const auto space = filter.find_first_of(L" \t");
        const auto token = filter.substr(0, space);
        filter = space == filter.npos ? std::wstring_view{} : filter.substr(space + 1);
        if (token.size() > 1 && token.front() == L'-') {
            query.excluded.emplace_back(token.substr(1));
            continue;
        }
        const auto colon = token.find(L':');
        if (colon != token.npos && colon > 0) {
            const auto key = token.substr(0, colon);
            const auto value = token.substr(colon + 1);
            if (text::EqualFolded(key, L"status")) query.status = std::wstring(value);
            else if (text::EqualFolded(key, L"priority") && !value.empty()) query.priority = value.front();
            else if (text::EqualFolded(key, L"tag")) query.tag = std::wstring(value);
            else if (text::EqualFolded(key, L"file")) query.file = std::wstring(value);
            else if ((text::EqualFolded(key, L"deadline") || text::EqualFolded(key, L"scheduled")) &&
                     text::EqualFolded(value, L"today")) query.today = true;
            else query.words.emplace_back(token);
            continue;
        }
        if (text::EqualFolded(token, L"today")) query.today = true;
        else query.words.emplace_back(token);
    }
    return query;
}

bool Matches(const Item& item, const Query& query) {
    if (!query.status.empty() && !text::EqualFolded(item.status, query.status)) return false;
    if (query.priority && towlower(item.priority) != towlower(query.priority)) return false;
    if (query.today && !item.today) return false;
    if (!query.file.empty() && !text::ContainsFolded(item.file, query.file)) return false;
    if (!query.tag.empty() && std::none_of(item.tags.begin(), item.tags.end(), [&](const auto& tag) {
            return text::EqualFolded(tag, query.tag);
        })) return false;
    if (std::any_of(query.excluded.begin(), query.excluded.end(), [&](const auto& word) {
            return text::ContainsFolded(item.title, word);
        })) return false;
    return std::all_of(query.words.begin(), query.words.end(), [&](const auto& word) {
        return text::ContainsFolded(item.title, word);
    });
}

void TakeTags(std::wstring_view& body, std::vector<std::wstring>& tags) {
    if (body.size() < 3 || body.back() != L':') return;
    const auto begin = body.rfind(L" :");
    if (begin == body.npos) return;
    const auto raw = body.substr(begin + 2);
    body = text::Trim(body.substr(0, begin));
    for (std::size_t index = 0; index < raw.size();) {
        if (raw[index] == L':') { ++index; continue; }
        const auto next = raw.find(L':', index);
        tags.emplace_back(raw.substr(index, next == raw.npos ? raw.npos : next - index));
        if (next == raw.npos) break;
        index = next + 1;
    }
}

struct Draft {
    Item item;
    bool active = false;
};

void Finish(Draft& draft, std::vector<Item>& items, bool& limited, const Query& query) {
    if (!draft.active) return;
    draft.active = false;
    if (draft.item.title.empty() || !Matches(draft.item, query)) return;
    if (items.size() >= maxItems) {
        limited = true;
        return;
    }
    items.push_back(std::move(draft.item));
}

void ParseLine(std::wstring_view line, Draft& draft, std::vector<Item>& items, bool& limited,
               const Query& query, const std::wstring& today, const Item& origin) {
    if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
    const auto trimmed = text::Trim(line);
    if (trimmed.empty()) return;
    if (draft.active && (trimmed.starts_with(L"DEADLINE:") || trimmed.starts_with(L"SCHEDULED:"))) {
        if (DateIn(trimmed) == today) draft.item.today = true;
        return;
    }
    const auto stars = trimmed.find_first_not_of(L'*');
    const bool headline = stars != trimmed.npos && stars > 0 && stars <= 12 &&
        (stars == trimmed.size() || trimmed[stars] == L' ');
    const bool checkbox = !headline && trimmed.starts_with(L"- [") && trimmed.size() >= 5 && trimmed[4] == L']';
    if (!headline && !checkbox) return;
    Finish(draft, items, limited, query);
    Item item = origin;
    auto body = trimmed;
    if (checkbox) {
        const bool done = trimmed[3] == L'x' || trimmed[3] == L'X';
        item.done = done;
        item.status = done ? L"DONE" : L"TODO";
        body = text::Trim(trimmed.substr(5));
    } else {
        body = text::Trim(trimmed.substr(stars));
        constexpr std::array keywords{L"TODO", L"NEXT", L"DONE", L"CNCL"};
        bool known = false;
        for (const auto* keyword : keywords) {
            const auto length = std::char_traits<wchar_t>::length(keyword);
            if (body.size() <= length || !body.starts_with(keyword) || body[length] != L' ') continue;
            item.status = keyword;
            item.done = DoneStatus(keyword);
            body = text::Trim(body.substr(length + 1));
            known = true;
            break;
        }
        if (!known) return;
        if (body.starts_with(L"[#") && body.size() > 4 && body[3] == L']' && body[4] == L' ') {
            item.priority = body[2];
            body = text::Trim(body.substr(4));
        }
        TakeTags(body, item.tags);
    }
    item.title = std::wstring(body);
    draft.item = std::move(item);
    draft.active = !draft.item.title.empty();
}

void ReadFile(const std::filesystem::path& file, std::vector<Item>& items, bool& limited, const Query& query,
              const std::wstring& today) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > maxBytes) return;
    std::ifstream input(file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return;
    if (bytes.starts_with("\xef\xbb\xbf")) bytes.erase(0, 3);
    const auto text = FromUtf8(bytes);
    if (!text) return;
    Item origin;
    origin.file = file.filename().wstring();
    origin.path = file;
    Draft draft;
    for (std::size_t line = 0; line <= text->size() && !limited;) {
        const auto end = text->find(L'\n', line);
        ParseLine(text->substr(line, end == text->npos ? text->npos : end - line),
                  draft, items, limited, query, today, origin);
        if (end == text->npos) break;
        line = end + 1;
    }
    Finish(draft, items, limited, query);
}

bool Skipped(const std::filesystem::path& directory) {
    const auto name = directory.filename().wstring();
    return name.empty() || name.front() == L'.' || name == L"build" || name == L"node_modules";
}

void Walk(const std::filesystem::path& directory, int depth, std::vector<Item>& items, bool& limited,
          std::size_t& files, const Query& query, const std::wstring& today) {
    if (limited || depth > maxDepth || files >= maxFiles) {
        limited = limited || files >= maxFiles;
        return;
    }
    std::error_code error;
    std::filesystem::directory_iterator item(directory, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::directory_iterator end;
    while (!error && item != end && !limited && files < maxFiles) {
        error.clear();
        if (!item->is_symlink(error) && !error && item->is_directory(error) && !error && !Skipped(item->path())) {
            Walk(item->path(), depth + 1, items, limited, files, query, today);
        } else if (!error && item->is_regular_file(error) && !error) {
            auto extension = item->path().extension().wstring();
            for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
            if (extension == L".org") {
                ++files;
                ReadFile(item->path(), items, limited, query, today);
            }
        }
        item.increment(error);
    }
    if (files >= maxFiles) limited = true;
}
}

ReadResult ReadFolder(const std::filesystem::path& folder, std::wstring_view filter) {
    ReadResult result;
    std::error_code error;
    if (folder.empty() || !std::filesystem::is_directory(folder, error) || error) {
        result.missing = true;
        return result;
    }
    std::size_t files = 0;
    Walk(folder, 0, result.items, result.limited, files, ParseQuery(filter), Today());
    return result;
}
}
