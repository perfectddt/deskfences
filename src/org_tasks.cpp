#include "org_tasks.h"
#include "storage.h"
#include "text_match.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <optional>

namespace orgtasks {
namespace {
constexpr std::uintmax_t maxBytes = 8 * 1024 * 1024;
constexpr int maxDepth = 64;

std::wstring Today() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t text[16]{};
    swprintf_s(text, L"%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
    return text;
}

std::wstring Stamp() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    static constexpr const wchar_t* days[]{L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};
    wchar_t text[48]{};
    swprintf_s(text, L"[%04u-%02u-%02u %s %02u:%02u]", time.wYear, time.wMonth, time.wDay,
               days[time.wDayOfWeek % 7], time.wHour, time.wMinute);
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

std::optional<std::string> ToUtf8(std::wstring_view value) {
    if (value.empty()) return std::string();
    const int written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (written <= 0) return std::nullopt;
    std::string out(written, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), out.data(), written, nullptr, nullptr)) return std::nullopt;
    return out;
}

bool Inside(const std::filesystem::path& folder, const std::filesystem::path& file) {
    std::error_code error;
    const auto root = std::filesystem::weakly_canonical(folder, error);
    if (error || root.empty()) return false;
    auto parent = file.parent_path();
    if (parent.empty()) parent = root;
    const auto canonical = std::filesystem::weakly_canonical(parent, error);
    if (error) return false;
    const auto rootText = root.wstring();
    const auto fileText = canonical.wstring();
    if (fileText.size() < rootText.size()) return false;
    if (!text::EqualFolded(std::wstring_view(fileText).substr(0, rootText.size()), rootText)) return false;
    return fileText.size() == rootText.size() || fileText[rootText.size()] == L'\\' || fileText[rootText.size()] == L'/';
}

std::optional<std::wstring> ReadText(const std::filesystem::path& file) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > maxBytes) return std::nullopt;
    std::ifstream input(file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (size && !input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return std::nullopt;
    if (bytes.starts_with("\xef\xbb\xbf")) bytes.erase(0, 3);
    return FromUtf8(bytes);
}

bool WriteText(const std::filesystem::path& file, std::wstring_view text) {
    const auto bytes = ToUtf8(text);
    return bytes && storage::WriteAtomically(file, [&](std::ostream& output) {
        output.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
    });
}

struct Located {
    std::wstring text;
    std::wstring newline = L"\n";
    std::size_t start = 0;
    std::size_t body = 0;
    std::size_t entry = 0;
    std::size_t end = 0;
    int level = 0;
    bool checkbox = false;
    std::uint64_t anchor = 0;
};

std::uint64_t AnchorOf(std::uint32_t file, std::uint32_t line) {
    return (static_cast<std::uint64_t>(file) << 32) | line;
}

std::wstring NewlineOf(std::wstring_view text) {
    return text.find(L"\r\n") != text.npos ? L"\r\n" : L"\n";
}

std::optional<Located> Locate(std::wstring_view text, std::uint64_t anchor) {
    const auto wanted = static_cast<std::uint32_t>(anchor);
    std::uint32_t index = 0;
    std::size_t offset = 0;
    while (offset <= text.size()) {
        const auto end = text.find(L'\n', offset);
        const auto raw = text.substr(offset, end == text.npos ? text.npos : end - offset);
        const auto row = raw.ends_with(L'\r') ? raw.substr(0, raw.size() - 1) : raw;
        const auto trimmed = text::Trim(row);
        const auto stars = trimmed.find_first_not_of(L'*');
        const bool headline = stars != trimmed.npos && stars > 0 && stars <= 12 &&
            (stars == trimmed.size() || trimmed[stars] == L' ');
        const bool checkbox = !headline && trimmed.starts_with(L"- [") && trimmed.size() >= 5 && trimmed[4] == L']';
        if ((headline || checkbox) && index + 1 == wanted) {
            Located located;
            located.text = std::wstring(text);
            located.newline = NewlineOf(text);
            located.start = offset;
            located.body = offset + raw.size();
            located.checkbox = checkbox;
            located.level = headline ? static_cast<int>(stars) : 0;
            located.anchor = anchor;
            std::size_t cursor = end == text.npos ? text.size() : end + 1;
            while (cursor <= text.size()) {
                const auto nextEnd = text.find(L'\n', cursor);
                const auto nextRaw = text.substr(cursor, nextEnd == text.npos ? text.npos : nextEnd - cursor);
                const auto nextRow = nextRaw.ends_with(L'\r') ? nextRaw.substr(0, nextRaw.size() - 1) : nextRaw;
                const auto following = text::Trim(nextRow);
                const bool planning = following.starts_with(L"DEADLINE:") || following.starts_with(L"SCHEDULED:") ||
                    following.starts_with(L"CLOSED:");
                if (!planning) break;
                if (nextEnd == text.npos) {
                    cursor = text.size();
                    break;
                }
                cursor = nextEnd + 1;
            }
            located.entry = cursor;
            while (cursor <= text.size()) {
                const auto nextEnd = text.find(L'\n', cursor);
                const auto nextRaw = text.substr(cursor, nextEnd == text.npos ? text.npos : nextEnd - cursor);
                const auto nextRow = nextRaw.ends_with(L'\r') ? nextRaw.substr(0, nextRaw.size() - 1) : nextRaw;
                const auto following = text::Trim(nextRow);
                const auto nextStars = following.find_first_not_of(L'*');
                const bool nextHeadline = nextStars != following.npos && nextStars > 0 && nextStars <= 12 &&
                    (nextStars == following.size() || following[nextStars] == L' ');
                if (nextHeadline && (!located.level || static_cast<int>(nextStars) <= located.level)) break;
                if (nextEnd == text.npos) {
                    cursor = text.size();
                    break;
                }
                cursor = nextEnd + 1;
            }
            located.end = cursor;
            return located;
        }
        if (end == text.npos) break;
        offset = end + 1;
        ++index;
    }
    return std::nullopt;
}

struct DateRule {
    enum class Kind { Any, On, Before, After, From, Until, Range } kind = Kind::Any;
    bool closed = false;
    bool scheduled = false;
    std::wstring start;
    std::wstring end;
};

// The headline levels a level: filter accepts, as a closed range. One that is not
// understood accepts nothing.
struct LevelRule {
    int low = 1;
    int high = 12;
};

struct Query {
    std::vector<std::wstring> status;
    wchar_t priority = 0;
    std::wstring tag;
    std::vector<std::wstring> files;
    bool filesAny = false;
    std::vector<DateRule> dates;
    std::vector<LevelRule> levels;
    // Parent titles. An empty one asks for an entry with no headline above it.
    std::vector<std::wstring> parents;
    std::vector<std::wstring> ancestors;
    std::vector<std::vector<std::wstring>> groups;
    std::vector<std::wstring> excluded;
};

std::wstring ShiftDate(const std::wstring& day, int delta) {
    SYSTEMTIME time{};
    if (swscanf_s(day.c_str(), L"%hu-%hu-%hu", &time.wYear, &time.wMonth, &time.wDay) != 3) return day;
    FILETIME file{};
    if (!SystemTimeToFileTime(&time, &file)) return day;
    ULARGE_INTEGER value{};
    value.LowPart = file.dwLowDateTime;
    value.HighPart = file.dwHighDateTime;
    const auto step = static_cast<unsigned long long>(24) * 60 * 60 * 10000000;
    if (delta < 0 && value.QuadPart < step * static_cast<unsigned long long>(-delta)) return day;
    value.QuadPart += step * static_cast<long long>(delta);
    file.dwLowDateTime = value.LowPart;
    file.dwHighDateTime = value.HighPart;
    return FileTimeToSystemTime(&file, &time)
        ? ([&] {
            wchar_t text[16]{};
            swprintf_s(text, L"%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
            return std::wstring(text);
        })()
        : day;
}

std::wstring NamedDate(std::wstring_view value, const std::wstring& today) {
    if (text::EqualFolded(value, L"today")) return today;
    if (text::EqualFolded(value, L"yesterday")) return ShiftDate(today, -1);
    if (text::EqualFolded(value, L"tomorrow")) return ShiftDate(today, 1);
    return std::wstring(value);
}

DateRule ParseDate(std::wstring_view value, bool closed, bool scheduled, const std::wstring& today) {
    DateRule rule;
    rule.closed = closed;
    rule.scheduled = scheduled;
    if (value.empty()) return rule;
    const auto range = value.find(L"..");
    if (range != value.npos) {
        rule.kind = DateRule::Kind::Range;
        rule.start = NamedDate(value.substr(0, range), today);
        rule.end = NamedDate(value.substr(range + 2), today);
        return rule;
    }
    auto relation = DateRule::Kind::On;
    if (value.starts_with(L">=")) { relation = DateRule::Kind::From; value.remove_prefix(2); }
    else if (value.starts_with(L"<=")) { relation = DateRule::Kind::Until; value.remove_prefix(2); }
    else if (value.starts_with(L">")) { relation = DateRule::Kind::After; value.remove_prefix(1); }
    else if (value.starts_with(L"<")) { relation = DateRule::Kind::Before; value.remove_prefix(1); }
    rule.kind = relation;
    rule.start = NamedDate(value, today);
    return rule;
}

std::optional<int> LevelNumber(std::wstring_view value) {
    value = text::Trim(value);
    if (value.empty()) return std::nullopt;
    int number = 0;
    for (const auto character : value) {
        if (character < L'0' || character > L'9') return std::nullopt;
        number = number * 10 + (character - L'0');
        if (number > 99) return std::nullopt;
    }
    return number;
}

LevelRule ParseLevel(std::wstring_view value) {
    const auto nothing = LevelRule{1, 0};
    const auto range = value.find(L"..");
    if (range != value.npos) {
        const auto first = LevelNumber(value.substr(0, range));
        const auto second = LevelNumber(value.substr(range + 2));
        return first && second ? LevelRule{*first, *second} : nothing;
    }
    bool from = false;
    bool until = false;
    bool strict = false;
    if (value.starts_with(L">=")) { from = true; value.remove_prefix(2); }
    else if (value.starts_with(L"<=")) { until = true; value.remove_prefix(2); }
    else if (value.starts_with(L">")) { from = true; strict = true; value.remove_prefix(1); }
    else if (value.starts_with(L"<")) { until = true; strict = true; value.remove_prefix(1); }
    const auto number = LevelNumber(value);
    if (!number) return nothing;
    if (from) return LevelRule{*number + strict, 12};
    if (until) return LevelRule{1, *number - strict};
    return LevelRule{*number, *number};
}

// The title a parent: or under: filter asks for. "none" asks for an entry with no
// headline above it.
std::wstring WantedTitle(std::wstring_view value) {
    const auto wanted = text::Trim(value);
    return text::EqualFolded(wanted, L"none") ? std::wstring{} : std::wstring(wanted);
}

void AddField(Query& query, std::wstring_view key, std::wstring_view value, const std::wstring& today) {
    if (text::EqualFolded(key, L"status") && !value.empty()) query.status.emplace_back(value);
    else if (text::EqualFolded(key, L"priority") && !value.empty()) query.priority = value.front();
    else if (text::EqualFolded(key, L"tag")) query.tag = std::wstring(value);
    else if (text::EqualFolded(key, L"title")) query.groups.push_back({std::wstring(value)});
    else if (text::EqualFolded(key, L"file")) {
        if (text::EqualFolded(value, L"all") || value == L"*") query.filesAny = true;
        else {
            while (!value.empty()) {
                const auto comma = value.find(L',');
                const auto name = text::Trim(value.substr(0, comma));
                if (!name.empty()) query.files.emplace_back(name);
                if (comma == value.npos) break;
                value.remove_prefix(comma + 1);
            }
        }
    } else if (text::EqualFolded(key, L"deadline") || text::EqualFolded(key, L"scheduled") ||
               text::EqualFolded(key, L"closed")) {
        query.dates.push_back(ParseDate(value, text::EqualFolded(key, L"closed"),
                                       text::EqualFolded(key, L"scheduled"), today));
    } else if (text::EqualFolded(key, L"level")) query.levels.push_back(ParseLevel(value));
    else if (text::EqualFolded(key, L"parent")) query.parents.push_back(WantedTitle(value));
    else if (text::EqualFolded(key, L"under")) query.ancestors.push_back(WantedTitle(value));
    else query.groups.push_back({std::wstring(key) + L":" + std::wstring(value)});
}

Query ParseQuery(std::wstring_view filter) {
    Query query;
    const auto today = Today();
    bool joinNext = false;
    const auto addChoices = [&](std::vector<std::wstring> choices) {
        if (choices.empty()) return;
        if (joinNext && !query.groups.empty()) {
            auto& group = query.groups.back();
            group.insert(group.end(), std::make_move_iterator(choices.begin()),
                         std::make_move_iterator(choices.end()));
        } else {
            query.groups.push_back(std::move(choices));
        }
        joinNext = false;
    };
    while (!filter.empty()) {
        const auto start = filter.find_first_not_of(L" \t");
        if (start == filter.npos) break;
        filter.remove_prefix(start);
        std::wstring token;
        if (filter.front() == L'\"') {
            filter.remove_prefix(1);
            const auto end = filter.find(L'\"');
            token = std::wstring(filter.substr(0, end));
            filter = end == filter.npos ? std::wstring_view{} : filter.substr(end + 1);
        } else {
            const auto space = filter.find_first_of(L" \t");
            token = std::wstring(filter.substr(0, space));
            filter = space == filter.npos ? std::wstring_view{} : filter.substr(space + 1);
        }
        if (token.empty()) continue;
        if (text::EqualFolded(token, L"OR") || token == L"|") {
            joinNext = true;
            continue;
        }
        if (token.size() > 1 && token.front() == L'-') {
            query.excluded.emplace_back(token.substr(1));
            joinNext = false;
            continue;
        }
        const auto bar = token.find(L'|');
        if (bar != token.npos && bar > 0 && bar + 1 < token.size()) {
            std::vector<std::wstring> choices;
            std::wstring_view rest = token;
            while (!rest.empty()) {
                const auto next = rest.find(L'|');
                const auto choice = text::Trim(rest.substr(0, next));
                if (!choice.empty()) choices.emplace_back(choice);
                if (next == rest.npos) break;
                rest.remove_prefix(next + 1);
            }
            addChoices(std::move(choices));
            continue;
        }
        const auto colon = token.find(L':');
        if (colon != token.npos && colon > 0 && colon + 1 < token.size()) {
            AddField(query, std::wstring_view(token).substr(0, colon),
                     std::wstring_view(token).substr(colon + 1), today);
            joinNext = false;
            continue;
        }
        addChoices({std::move(token)});
    }
    return query;
}

bool DateMatches(std::wstring_view date, const DateRule& rule) {
    if (rule.kind == DateRule::Kind::Any) return !date.empty();
    if (date.empty()) return false;
    switch (rule.kind) {
    case DateRule::Kind::On: return date == rule.start;
    case DateRule::Kind::Before: return date < rule.start;
    case DateRule::Kind::After: return date > rule.start;
    case DateRule::Kind::From: return date >= rule.start;
    case DateRule::Kind::Until: return date <= rule.start;
    case DateRule::Kind::Range: return date >= rule.start && date <= rule.end;
    case DateRule::Kind::Any: return true;
    }
    return false;
}

bool MatchesQuery(const Item& item, const Query& query) {
    if (!query.status.empty() && std::none_of(query.status.begin(), query.status.end(), [&](const auto& status) {
            return text::EqualFolded(item.status, status);
        })) return false;
    if (query.priority && towlower(item.priority) != towlower(query.priority)) return false;
    if (!query.filesAny && !query.files.empty() && std::none_of(query.files.begin(), query.files.end(), [&](const auto& file) {
            return text::ContainsFolded(item.file, file);
        })) return false;
    if (!query.tag.empty() && std::none_of(item.tags.begin(), item.tags.end(), [&](const auto& tag) {
            return text::EqualFolded(tag, query.tag);
        })) return false;
    if (std::any_of(query.dates.begin(), query.dates.end(), [&](const auto& rule) {
            const auto& date = rule.closed ? item.closed : rule.scheduled ? item.scheduled : item.deadline;
            return !DateMatches(date, rule);
        })) return false;
    if (std::any_of(query.excluded.begin(), query.excluded.end(), [&](const auto& word) {
            return text::ContainsFolded(item.title, word);
        })) return false;
    if (std::any_of(query.levels.begin(), query.levels.end(), [&](const auto& rule) {
            return item.level < rule.low || item.level > rule.high;
        })) return false;
    // The first ancestor is the parent. An empty title asks for an entry with no headline above it.
    const auto parent = item.ancestors.empty() ? std::wstring_view{} : std::wstring_view(item.ancestors.front());
    if (std::any_of(query.parents.begin(), query.parents.end(), [&](const auto& wanted) {
            return wanted.empty() ? !item.ancestors.empty() : !text::ContainsFolded(parent, wanted);
        })) return false;
    if (std::any_of(query.ancestors.begin(), query.ancestors.end(), [&](const auto& wanted) {
            return wanted.empty() ? !item.ancestors.empty()
                : std::none_of(item.ancestors.begin(), item.ancestors.end(), [&](const auto& title) {
                      return text::ContainsFolded(title, wanted);
                  });
        })) return false;
    return std::all_of(query.groups.begin(), query.groups.end(), [&](const auto& choices) {
        return std::any_of(choices.begin(), choices.end(), [&](const auto& word) {
            return text::ContainsFolded(item.title, word) || text::EqualFolded(item.status, word);
        });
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

void Finish(Draft& draft, std::vector<Item>& items, bool&, const Query& query) {
    if (!draft.active) return;
    draft.active = false;
    if (draft.item.title.empty() || !MatchesQuery(draft.item, query)) return;
    items.push_back(std::move(draft.item));
}

std::wstring PlainTitle(std::wstring_view trimmed);

void ParseLine(std::wstring_view line, Draft& draft, std::vector<Item>& items, bool& limited,
               const Query& query, const std::wstring& today, const Item& origin, std::uint32_t lineNumber,
               std::vector<Headline>& open, bool plainHeadlines) {
    if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
    const auto trimmed = text::Trim(line);
    if (trimmed.empty()) return;
    if (draft.active && (trimmed.starts_with(L"DEADLINE:") || trimmed.starts_with(L"SCHEDULED:") ||
                         trimmed.starts_with(L"CLOSED:"))) {
        const auto date = DateIn(trimmed);
        if (trimmed.starts_with(L"DEADLINE:")) draft.item.deadline = date;
        else if (trimmed.starts_with(L"SCHEDULED:")) draft.item.scheduled = date;
        else draft.item.closed = date;
        if (date == today) draft.item.today = true;
        return;
    }
    const auto stars = trimmed.find_first_not_of(L'*');
    const bool headline = stars != trimmed.npos && stars > 0 && stars <= 12 &&
        (stars == trimmed.size() || trimmed[stars] == L' ');
    const bool checkbox = !headline && trimmed.starts_with(L"- [") && trimmed.size() >= 5 && trimmed[4] == L']';
    if (!headline && !checkbox) return;
    // A headline closes every one above it that is not shallower.
    if (headline) {
        while (!open.empty() && open.back().level >= static_cast<int>(stars)) open.pop_back();
    }
    Finish(draft, items, limited, query);
    Item item = origin;
    item.anchor = AnchorOf(0, lineNumber);
    item.level = headline ? static_cast<int>(stars) : (open.empty() ? 1 : std::min(open.back().level + 1, 12));
    item.ancestors.reserve(open.size());
    for (auto heading = open.rbegin(); heading != open.rend(); ++heading) item.ancestors.push_back(heading->title);
    auto body = trimmed;
    if (checkbox) {
        const bool done = trimmed[3] == L'x' || trimmed[3] == L'X';
        item.checkbox = true;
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
        if (!known) {
            if (!plainHeadlines) {
                open.push_back({item.level, PlainTitle(trimmed), 0});
                return;
            }
            item.plain = true;
        }
        if (body.starts_with(L"[#") && body.size() > 4 && body[3] == L']' && body[4] == L' ') {
            item.priority = body[2];
            body = text::Trim(body.substr(4));
        }
        TakeTags(body, item.tags);
    }
    item.title = std::wstring(body);
    // The plain title, as the parent list shows it.
    if (headline) open.push_back({item.level, item.title, 0});
    draft.item = std::move(item);
    draft.item.anchor = AnchorOf(0, lineNumber);
    draft.active = !draft.item.title.empty();
}

void ReadFile(const std::filesystem::path& file, std::uint32_t fileId, std::vector<Item>& items, bool& limited,
              const Query& query, const std::wstring& today, bool plainHeadlines) {
    const auto text = ReadText(file);
    if (!text) {
        limited = true;
        return;
    }
    Item origin;
    origin.file = file.filename().wstring();
    origin.path = file;
    Draft draft;
    std::vector<Headline> open;
    std::uint32_t lineNumber = 0;
    for (std::size_t line = 0; line <= text->size();) {
        const auto end = text->find(L'\n', line);
        ++lineNumber;
        ParseLine(text->substr(line, end == text->npos ? text->npos : end - line),
                  draft, items, limited, query, today, origin, lineNumber, open, plainHeadlines);
        if (draft.active && static_cast<std::uint32_t>(draft.item.anchor) == lineNumber)
            draft.item.anchor = AnchorOf(fileId, lineNumber);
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
          std::size_t& files, const Query& query, const std::wstring& today, bool plainHeadlines) {
    if (depth > maxDepth) {
        limited = true;
        return;
    }
    std::error_code error;
    std::filesystem::directory_iterator item(directory, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::directory_iterator end;
    while (!error && item != end) {
        error.clear();
        if (!item->is_symlink(error) && !error && item->is_directory(error) && !error && !Skipped(item->path())) {
            Walk(item->path(), depth + 1, items, limited, files, query, today, plainHeadlines);
        } else if (!error && item->is_regular_file(error) && !error) {
            auto extension = item->path().extension().wstring();
            for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
            if (extension == L".org") {
                std::error_code sizeError;
                if (std::filesystem::file_size(item->path(), sizeError) > maxBytes || sizeError) limited = true;
                else {
                    ++files;
                    ReadFile(item->path(), static_cast<std::uint32_t>(files), items, limited, query, today, plainHeadlines);
                }
            }
        }
        item.increment(error);
    }
    if (error) limited = true;
}

std::wstring PlainTitle(std::wstring_view trimmed) {
    const auto stars = trimmed.find_first_not_of(L'*');
    if (stars == trimmed.npos || stars == 0 || stars > 12) return {};
    if (stars < trimmed.size() && trimmed[stars] != L' ') return {};
    auto body = text::Trim(trimmed.substr(stars));
    constexpr std::array keywords{L"TODO", L"NEXT", L"DONE", L"CNCL"};
    for (const auto* keyword : keywords) {
        const auto length = std::char_traits<wchar_t>::length(keyword);
        if (body.size() <= length || !body.starts_with(keyword) || body[length] != L' ') continue;
        body = text::Trim(body.substr(length + 1));
        break;
    }
    if (body.starts_with(L"[#") && body.size() > 4 && body[3] == L']' && (body.size() == 4 || body[4] == L' '))
        body = text::Trim(body.substr(std::min<std::size_t>(body.size(), 4)));
    std::vector<std::wstring> tags;
    TakeTags(body, tags);
    return std::wstring(body);
}

std::wstring ShiftHeadlines(std::wstring_view block, std::wstring_view newline, int shift) {
    if (!shift || newline.empty()) return std::wstring(block);
    std::wstring shifted;
    for (std::size_t offset = 0; offset < block.size();) {
        const auto end = block.find(newline, offset);
        const auto row = block.substr(offset, end == block.npos ? block.npos : end - offset);
        const auto trimmed = text::Trim(row);
        const auto stars = trimmed.find_first_not_of(L'*');
        if (stars != trimmed.npos && stars > 0 && stars <= 12 &&
            (stars == trimmed.size() || trimmed[stars] == L' ')) {
            const int level = std::clamp(static_cast<int>(stars) + shift, 1, 12);
            shifted.append(static_cast<std::size_t>(level), L'*');
            shifted.append(trimmed.substr(stars));
        } else shifted.append(row);
        if (end == block.npos) break;
        shifted.append(newline);
        offset = end + newline.size();
    }
    return shifted;
}
}

struct Matcher::Parsed {
    Query query;
};

Matcher::Matcher(std::wstring_view filter) : parsed_(std::make_unique<Parsed>()) {
    parsed_->query = ParseQuery(filter);
}
Matcher::~Matcher() = default;
Matcher::Matcher(Matcher&&) noexcept = default;
Matcher& Matcher::operator=(Matcher&&) noexcept = default;

bool Matcher::Matches(const Item& item) const {
    return MatchesQuery(item, parsed_->query);
}

bool Matches(const Item& item, std::wstring_view filter) {
    return Matcher(filter).Matches(item);
}

ReadResult ReadFolder(const std::filesystem::path& folder, std::wstring_view filter, bool plainHeadlines) {
    ReadResult result;
    std::error_code error;
    if (folder.empty() || !std::filesystem::is_directory(folder, error) || error) {
        result.missing = true;
        return result;
    }
    std::size_t files = 0;
    Walk(folder, 0, result.items, result.limited, files, ParseQuery(filter), Today(), plainHeadlines);
    return result;
}

std::optional<std::filesystem::path> FindFile(const std::filesystem::path& folder, std::uint32_t fileId) {
    std::size_t seen = 0;
    std::optional<std::filesystem::path> found;
    const auto walk = [&](auto&& self, const std::filesystem::path& directory, int depth) -> void {
        if (found || depth > maxDepth) return;
        std::error_code error;
        std::filesystem::directory_iterator item(directory, std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::directory_iterator end;
        while (!error && item != end && !found) {
            error.clear();
            if (!item->is_symlink(error) && !error && item->is_directory(error) && !error && !Skipped(item->path())) {
                self(self, item->path(), depth + 1);
            } else if (!error && item->is_regular_file(error) && !error) {
                auto extension = item->path().extension().wstring();
                for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
                if (extension == L".org") {
                    ++seen;
                    if (seen == fileId) found = item->path();
                }
            }
            item.increment(error);
        }
    };
    walk(walk, folder, 0);
    return found;
}

std::wstring EscapeJson(std::wstring_view value) {
    std::wstring out;
    for (const auto character : value) {
        if (character == L'\\' || character == L'"') out += L'\\';
        if (character == L'\n') out += L"\\n";
        else if (character == L'\r') out += L"\\r";
        else out += character;
    }
    return out;
}

bool RememberTrash(const std::filesystem::path& folder, const std::filesystem::path& file, std::wstring_view block) {
    const auto trash = folder / L"orglist-trash.json";
    std::wstring existing = L"[]";
    if (const auto stored = ReadText(trash)) existing = *stored;
    const auto end = existing.find_last_of(L']');
    if (end == existing.npos) return false;
    const bool empty = existing.find(L'{') == existing.npos;
    const auto record = (empty ? L"" : L",") + std::wstring(L"{\"file\":\"") + EscapeJson(file.wstring()) +
        L"\",\"text\":\"" + EscapeJson(block) + L"\"}";
    existing.insert(end, record);
    return WriteText(trash, existing);
}

std::wstring NormalizeBody(std::wstring body) {
    for (std::size_t at = 0; (at = body.find(L'\n', at)) != body.npos; ++at) {
        if (at == 0 || body[at - 1] != L'\r') {
            body.insert(at, 1, L'\r');
            ++at;
        }
    }
    while (body.ends_with(L'\r') || body.ends_with(L'\n')) body.pop_back();
    return body;
}

std::wstring FormatHeadline(int level, const Edit& edit, std::wstring_view newline) {
    std::wstring line(static_cast<std::size_t>(std::clamp(level, 1, 12)), L'*');
    line += L' ';
    if (!edit.plain) {
        line += edit.status.empty() ? L"TODO" : edit.status;
        if (edit.priority >= L'A' && edit.priority <= L'H') {
            line += L" [#";
            line += edit.priority;
            line += L']';
        }
        line += L' ';
    } else if (edit.priority >= L'A' && edit.priority <= L'H') {
        line += L"[#";
        line += edit.priority;
        line += L"] ";
    }
    line += edit.title;
    if (!edit.tags.empty()) {
        line += L" :";
        for (const auto& tag : edit.tags) {
            if (tag.empty()) continue;
            line += tag;
            line += L':';
        }
    }
    line += newline;
    if (!edit.scheduled.empty()) line += L"SCHEDULED: <" + edit.scheduled + L">" + std::wstring(newline);
    if (!edit.deadline.empty()) line += L"DEADLINE: <" + edit.deadline + L">" + std::wstring(newline);
    if (DoneStatus(edit.status)) line += L"CLOSED: " + Stamp() + std::wstring(newline);
    return line;
}

Result Add(const std::filesystem::path& folder, const std::filesystem::path& file, std::wstring_view lines) {
    if (!Inside(folder, file) || file.extension() != L".org") return Result::Rejected;
    std::wstring text;
    if (const auto stored = ReadText(file)) text = *stored;
    else {
        std::error_code error;
        if (std::filesystem::exists(file, error)) return Result::Rejected;
    }
    const auto newline = text.empty() ? L"\n" : NewlineOf(text);
    std::wstring block;
    for (std::size_t offset = 0; offset <= lines.size();) {
        const auto end = lines.find(L'\n', offset);
        auto row = lines.substr(offset, end == lines.npos ? lines.npos : end - offset);
        if (row.ends_with(L'\r')) row.remove_suffix(1);
        row = text::Trim(row);
        if (!row.empty()) {
            Edit edit;
            edit.title = std::wstring(row);
            edit.status = L"TODO";
            block += FormatHeadline(1, edit, newline);
        }
        if (end == lines.npos) break;
        offset = end + 1;
    }
    if (block.empty()) return Result::Rejected;
    if (!text.empty() && !text.ends_with(L'\n')) text += newline;
    text += block;
    return WriteText(file, text) ? Result::Ok : Result::WriteFailed;
}

Result Update(const std::filesystem::path& folder, std::uint64_t anchor, const Edit& edit) {
    const auto file = FindFile(folder, static_cast<std::uint32_t>(anchor >> 32));
    if (!file) return Result::Missing;
    const auto text = ReadText(*file);
    if (!text) return Result::Changed;
    const auto located = Locate(*text, anchor);
    if (!located) return Result::Changed;
    if (edit.title.empty() || edit.title.find_first_of(L"\r\n") != edit.title.npos) return Result::Rejected;
    std::wstring next = text->substr(0, located->start);
    if (located->checkbox) {
        if (edit.body) return Result::Rejected;
        const auto row = text->substr(located->start, located->body - located->start);
        const auto mark = row.find(L"- [");
        if (mark == row.npos || mark + 3 >= row.size()) return Result::Changed;
        next += row.substr(0, mark + 3);
        next += DoneStatus(edit.status) ? L'x' : L' ';
        const auto close = row.find(L']', mark);
        if (close == row.npos) return Result::Changed;
        next += row.substr(close);
        next += text->substr(located->body);
    } else {
        Edit written = edit;
        if (written.status.empty() && !written.plain) written.status = L"TODO";
        next += FormatHeadline(located->level, written, located->newline);
        if (written.body) {
            const auto body = NormalizeBody(*written.body);
            if (!body.empty()) {
                next += body;
                next += located->newline;
            }
            next += text->substr(located->end);
        } else {
            next += text->substr(located->entry);
        }
    }
    return WriteText(*file, next) ? Result::Ok : Result::WriteFailed;
}

std::optional<std::wstring> ReadBody(const std::filesystem::path& folder, std::uint64_t anchor) {
    const auto file = FindFile(folder, static_cast<std::uint32_t>(anchor >> 32));
    if (!file) return std::nullopt;
    const auto text = ReadText(*file);
    if (!text) return std::nullopt;
    const auto located = Locate(*text, anchor);
    if (!located || located->checkbox) return std::nullopt;
    if (located->end <= located->entry) return std::wstring();
    return std::wstring(text->substr(located->entry, located->end - located->entry));
}

std::wstring ForEditor(std::wstring text) {
    for (std::size_t at = 0; (at = text.find(L'\n', at)) != text.npos; ++at) {
        if (at == 0 || text[at - 1] != L'\r') {
            text.insert(at, 1, L'\r');
            ++at;
        }
    }
    while (text.ends_with(L'\n') || text.ends_with(L'\r')) text.pop_back();
    return text;
}

std::optional<std::wstring> ReadEntry(const std::filesystem::path& folder, std::uint64_t anchor) {
    const auto file = FindFile(folder, static_cast<std::uint32_t>(anchor >> 32));
    if (!file) return std::nullopt;
    const auto text = ReadText(*file);
    if (!text) return std::nullopt;
    const auto located = Locate(*text, anchor);
    if (!located || located->checkbox) return std::nullopt;
    if (located->end <= located->start) return std::wstring();
    return ForEditor(std::wstring(text->substr(located->start, located->end - located->start)));
}

std::wstring TextBelowHeadline(std::wstring_view text) {
    std::wstring flat;
    flat.reserve(text.size());
    for (const auto character : text) if (character != L'\r') flat.push_back(character);
    std::size_t at = 0;
    while (at < flat.size()) {
        const auto end = flat.find(L'\n', at);
        const auto row = text::Trim(std::wstring_view(flat).substr(at, end == flat.npos ? flat.npos : end - at));
        if (!row.empty()) break;
        if (end == flat.npos) return {};
        at = end + 1;
    }
    if (at >= flat.size()) return {};
    const auto firstEnd = flat.find(L'\n', at);
    const auto first = text::Trim(std::wstring_view(flat).substr(at, firstEnd == flat.npos ? flat.npos : firstEnd - at));
    const auto stars = first.find_first_not_of(L'*');
    const bool headline = stars != first.npos && stars > 0 && stars <= 12 &&
        (stars == first.size() || first[stars] == L' ');
    if (!headline) return ForEditor(std::wstring(text));
    std::size_t cursor = firstEnd == flat.npos ? flat.size() : firstEnd + 1;
    while (cursor < flat.size()) {
        const auto stop = flat.find(L'\n', cursor);
        const auto row = text::Trim(std::wstring_view(flat).substr(cursor, stop == flat.npos ? flat.npos : stop - cursor));
        if (row.starts_with(L"DEADLINE:") || row.starts_with(L"SCHEDULED:") || row.starts_with(L"CLOSED:")) {
            cursor = stop == flat.npos ? flat.size() : stop + 1;
            continue;
        }
        break;
    }
    return ForEditor(flat.substr(cursor));
}

std::vector<std::wstring> OrgFiles(const std::filesystem::path& folder) {
    std::vector<std::wstring> files;
    std::error_code error;
    if (!folder.empty() && std::filesystem::is_directory(folder, error) && !error) {
        for (std::filesystem::recursive_directory_iterator entry(folder,
                 std::filesystem::directory_options::skip_permission_denied, error), end;
             !error && entry != end; entry.increment(error)) {
            if (!entry->is_regular_file(error) || error) continue;
            auto extension = entry->path().extension().wstring();
            for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
            if (extension != L".org") continue;
            error.clear();
            const auto relative = std::filesystem::relative(entry->path(), folder, error);
            if (error || relative.empty() || relative.is_absolute()) continue;
            bool escapes = false;
            for (const auto& part : relative) if (part == L"..") escapes = true;
            if (!escapes) files.push_back(relative.wstring());
        }
    }
    if (std::find(files.begin(), files.end(), L"inbox.org") == files.end()) files.emplace_back(L"inbox.org");
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    return files;
}

std::vector<Headline> Headlines(const std::filesystem::path& folder, const std::filesystem::path& file) {
    std::vector<Headline> headlines;
    if (!Inside(folder, file)) return headlines;
    const auto text = ReadText(file);
    if (!text) return headlines;
    std::uint32_t lineNumber = 0;
    for (std::size_t line = 0; line <= text->size();) {
        const auto end = text->find(L'\n', line);
        ++lineNumber;
        auto row = std::wstring_view(*text).substr(line, end == text->npos ? text->npos : end - line);
        if (row.ends_with(L'\r')) row.remove_suffix(1);
        const auto trimmed = text::Trim(row);
        const auto stars = trimmed.find_first_not_of(L'*');
        const bool headline = stars != trimmed.npos && stars > 0 && stars <= 12 &&
            (stars == trimmed.size() || trimmed[stars] == L' ');
        if (headline) {
            Headline item;
            item.level = static_cast<int>(stars);
            item.anchor = AnchorOf(0, lineNumber);
            item.title = PlainTitle(trimmed);
            if (!item.title.empty()) headlines.push_back(std::move(item));
        }
        if (end == text->npos) break;
        line = end + 1;
    }
    return headlines;
}

Result AddEntry(const std::filesystem::path& folder, const std::filesystem::path& file,
                const Edit& edit, std::uint64_t parent) {
    if (!Inside(folder, file) || file.extension() != L".org") return Result::Rejected;
    if (edit.title.empty() || edit.title.find_first_of(L"\r\n") != edit.title.npos) return Result::Rejected;
    std::wstring text;
    if (const auto stored = ReadText(file)) text = *stored;
    else {
        std::error_code error;
        if (std::filesystem::exists(file, error)) return Result::Rejected;
    }
    Edit written = edit;
    if (written.status.empty()) written.status = L"TODO";
    if (parent) {
        const auto located = Locate(text, parent);
        if (!located || located->checkbox || located->level <= 0) return Result::Changed;
        std::wstring block = FormatHeadline(std::clamp(located->level + 1, 1, 12), written, located->newline);
        if (written.body) {
            const auto body = NormalizeBody(*written.body);
            if (!body.empty()) {
                block += body;
                block += located->newline;
            }
        }
        text.insert(located->end, block);
        return WriteText(file, text) ? Result::Ok : Result::WriteFailed;
    }
    const auto newline = text.empty() ? L"\n" : NewlineOf(text);
    if (!text.empty() && !text.ends_with(L'\n')) text += newline;
    text += FormatHeadline(1, written, newline);
    if (written.body) {
        const auto body = NormalizeBody(*written.body);
        if (!body.empty()) {
            text += body;
            text += newline;
        }
    }
    return WriteText(file, text) ? Result::Ok : Result::WriteFailed;
}

Result Remove(const std::filesystem::path& folder, std::uint64_t anchor) {
    const auto file = FindFile(folder, static_cast<std::uint32_t>(anchor >> 32));
    if (!file) return Result::Missing;
    const auto text = ReadText(*file);
    if (!text) return Result::Changed;
    const auto located = Locate(*text, anchor);
    if (!located) return Result::Changed;
    const auto block = std::wstring_view(*text).substr(located->start, located->end - located->start);
    const auto next = text->substr(0, located->start) + text->substr(located->end);
    if (!WriteText(*file, next)) return Result::WriteFailed;
    if (!RememberTrash(folder, *file, block)) {
        WriteText(*file, *text);
        return Result::WriteFailed;
    }
    return Result::Ok;
}

Result Move(const std::filesystem::path& folder, std::uint64_t anchor, const MoveTarget& target) {
    const auto sourceFile = FindFile(folder, static_cast<std::uint32_t>(anchor >> 32));
    if (!sourceFile || !Inside(folder, target.file)) return Result::Missing;
    const auto sourceText = ReadText(*sourceFile);
    if (!sourceText) return Result::Changed;
    const auto source = Locate(*sourceText, anchor);
    if (!source) return Result::Changed;
    std::wstring block(std::wstring_view(*sourceText).substr(source->start, source->end - source->start));
    const bool same = *sourceFile == target.file;
    std::wstring destinationText = same ? *sourceText : L"";
    if (!same) {
        auto destination = ReadText(target.file);
        if (!destination) return Result::Changed;
        destinationText = std::move(*destination);
    }
    // Only a child placement changes stars. Appending to a file keeps the original levels.
    int shift = 0;
    std::size_t insertAt = destinationText.size();
    if (target.after) {
        const auto parent = Locate(destinationText, target.after);
        if (!parent || (target.asChild && (parent->checkbox || parent->level <= 0))) return Result::Changed;
        if (same && parent->start >= source->start && parent->start < source->end) return Result::Rejected;
        insertAt = parent->end;
        if (target.asChild) shift = parent->level + 1 - source->level;
    } else if (target.asChild) return Result::Rejected;
    block = ShiftHeadlines(block, source->newline, shift);
    if (same) {
        if (insertAt >= source->end) insertAt -= source->end - source->start;
        else if (insertAt > source->start) return Result::Rejected;
        std::wstring next = sourceText->substr(0, source->start) + sourceText->substr(source->end);
        if (insertAt > next.size()) insertAt = next.size();
        next.insert(insertAt, block);
        return WriteText(*sourceFile, next) ? Result::Ok : Result::WriteFailed;
    }
    if (insertAt > destinationText.size()) insertAt = destinationText.size();
    destinationText.insert(insertAt, block);
    const auto removed = sourceText->substr(0, source->start) + sourceText->substr(source->end);
    if (!WriteText(*sourceFile, removed)) return Result::WriteFailed;
    if (!WriteText(target.file, destinationText)) {
        WriteText(*sourceFile, *sourceText);
        return Result::WriteFailed;
    }
    return Result::Ok;
}
}
