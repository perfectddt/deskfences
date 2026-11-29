#include "todo_tasks.h"

#include <algorithm>

namespace todo {
namespace {
std::wstring_view Line(std::wstring_view text, std::size_t& offset) {
    if (offset > text.size()) return {};
    const auto end = text.find(L'\n', offset);
    const auto row = text.substr(offset, end == text.npos ? text.npos : end - offset);
    offset = end == text.npos ? text.size() + 1 : end + 1;
    return row.ends_with(L'\r') ? row.substr(0, row.size() - 1) : row;
}
}

std::wstring SerializeLocal(const std::vector<Item>& items) {
    std::wstring text;
    for (const auto& item : items) {
        if (!text.empty()) text += L"\r\n";
        text += item.mark == L'x' || item.mark == L'!' ? item.mark : L' ';
        if (item.today) text += L'@';
        text += item.text;
    }
    return text;
}

std::vector<Item> ParseLocal(std::wstring_view stored) {
    std::vector<Item> items;
    std::size_t offset = 0;
    while (offset <= stored.size()) {
        auto row = Line(stored, offset);
        if (!row.empty()) {
            Item item;
            item.mark = row.front() == L'x' || row.front() == L'!' ? row.front() : L' ';
            row.remove_prefix(1);
            item.today = !row.empty() && row.front() == L'@';
            if (item.today) row.remove_prefix(1);
            item.text = std::wstring(row);
            if (!item.text.empty()) items.push_back(std::move(item));
        }
    }
    return items;
}

bool Visible(const Item& item, View view) {
    switch (view) {
    case View::Today: return item.today && item.mark != L'x';
    case View::Important: return item.mark == L'!';
    case View::Done: return item.mark == L'x';
    case View::All: return item.mark != L'x';
    }
    return false;
}

int Count(const std::vector<Item>& items, View view) {
    return static_cast<int>(std::count_if(items.begin(), items.end(), [view](const auto& item) {
        return Visible(item, view);
    }));
}

std::vector<Item> FromOrg(const orgtasks::ReadResult& result) {
    std::vector<Item> items;
    items.reserve(result.items.size());
    for (const auto& source : result.items) {
        Item item;
        item.mark = source.done ? L'x' : source.priority == L'A' || source.priority == L'a' ? L'!' : L' ';
        item.today = source.today;
        item.text = source.title;
        item.file = source.file;
        item.path = source.path;
        items.push_back(std::move(item));
    }
    return items;
}

std::optional<Settings> ParseSettings(std::wstring_view stored) {
    Settings settings;
    std::size_t offset = 0;
    const auto enabled = Line(stored, offset);
    if (enabled.empty()) return std::nullopt;
    if (enabled == L"1") settings.enabled = true;
    else if (enabled != L"0") return std::nullopt;
    const auto folder = Line(stored, offset);
    const auto filter = Line(stored, offset);
    if (offset < stored.size()) return std::nullopt;
    settings.orgFolder = std::filesystem::path(folder);
    if (!filter.empty()) settings.filter = std::wstring(filter);
    if (settings.orgFolder.native().size() > 32767 || settings.filter.size() > 240) return std::nullopt;
    return settings;
}

std::wstring SerializeSettings(const Settings& settings) {
    return std::to_wstring(settings.enabled ? 1 : 0) + L"\r\n" + settings.orgFolder.native() + L"\r\n" + settings.filter;
}

}
