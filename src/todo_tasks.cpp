#include "todo_tasks.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace todo {
namespace {
std::wstring_view Line(std::wstring_view text, std::size_t& offset) {
    if (offset > text.size()) return {};
    const auto end = text.find(L'\n', offset);
    const auto row = text.substr(offset, end == text.npos ? text.npos : end - offset);
    offset = end == text.npos ? text.size() + 1 : end + 1;
    return row.ends_with(L'\r') ? row.substr(0, row.size() - 1) : row;
}

constexpr wchar_t base64Alphabet[] =
    L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// Bodies are serialized as Base64 of the UTF-16 bytes. Keeping the alphabet free of
// '\t' and '\r\n' lets the notes file stay one item per line and remain compatible
// with notes written before the field existed.
std::wstring EncodeBody(std::wstring_view text) {
    if (text.empty()) return {};
    const auto byteCount = static_cast<int>(text.size() * sizeof(wchar_t));
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
    std::wstring out;
    out.reserve(static_cast<std::size_t>((byteCount + 2) / 3) * 4);
    for (int offset = 0; offset < byteCount; offset += 3) {
        const unsigned a = bytes[offset];
        const unsigned b = offset + 1 < byteCount ? bytes[offset + 1] : 0;
        const unsigned c = offset + 2 < byteCount ? bytes[offset + 2] : 0;
        out += base64Alphabet[a >> 2];
        out += base64Alphabet[((a & 0x03) << 4) | (b >> 4)];
        out += offset + 1 < byteCount ? base64Alphabet[((b & 0x0F) << 2) | (c >> 6)] : L'=';
        out += offset + 2 < byteCount ? base64Alphabet[c & 0x3F] : L'=';
    }
    return out;
}

int Base64Value(wchar_t c) {
    if (c >= L'A' && c <= L'Z') return c - L'A';
    if (c >= L'a' && c <= L'z') return c - L'a' + 26;
    if (c >= L'0' && c <= L'9') return c - L'0' + 52;
    if (c == L'+') return 62;
    if (c == L'/') return 63;
    return -1;
}

std::optional<std::wstring> DecodeBody(std::wstring_view encoded) {
    if (encoded.empty()) return std::wstring();
    if (encoded.size() % 4 != 0) return std::nullopt;
    std::string bytes;
    bytes.reserve(encoded.size() / 4 * 3);
    for (std::size_t offset = 0; offset < encoded.size(); offset += 4) {
        const int a = Base64Value(encoded[offset]);
        const int b = Base64Value(encoded[offset + 1]);
        if (a < 0 || b < 0) return std::nullopt;
        const bool pad2 = encoded[offset + 2] == L'=';
        const bool pad3 = encoded[offset + 3] == L'=';
        const int c = pad2 ? 0 : Base64Value(encoded[offset + 2]);
        const int d = pad3 ? 0 : Base64Value(encoded[offset + 3]);
        if (!pad2 && c < 0) return std::nullopt;
        if (!pad3 && d < 0) return std::nullopt;
        const unsigned value = (static_cast<unsigned>(a) << 18) | (static_cast<unsigned>(b) << 12) |
                               (static_cast<unsigned>(c) << 6) | static_cast<unsigned>(d);
        bytes.push_back(static_cast<char>((value >> 16) & 0xFF));
        if (!pad2) bytes.push_back(static_cast<char>((value >> 8) & 0xFF));
        if (!pad3) bytes.push_back(static_cast<char>(value & 0xFF));
    }
    if (bytes.size() % sizeof(wchar_t) != 0) return std::nullopt;
    std::wstring out(bytes.size() / sizeof(wchar_t), L'\0');
    if (!bytes.empty()) std::memcpy(out.data(), bytes.data(), bytes.size());
    return out;
}
}

std::wstring SerializeLocal(const std::vector<Item>& items) {
    std::wstring text;
    for (const auto& item : items) {
        if (!text.empty()) text += L"\r\n";
        text += item.mark == L'x' || item.mark == L'!' ? item.mark : L' ';
        if (item.today) text += L'@';
        if (item.color >= 1 && item.color <= 8) text += static_cast<wchar_t>(L'0' + item.color);
        text += item.text;
        if (!item.body.empty()) {
            text += L'\t';
            text += EncodeBody(item.body);
        }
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
            if (!row.empty() && row.front() >= L'1' && row.front() <= L'8') {
                item.color = row.front() - L'0';
                row.remove_prefix(1);
            }
            const auto tab = row.find(L'\t');
            if (tab != row.npos) {
                if (const auto body = DecodeBody(row.substr(tab + 1))) item.body = std::move(*body);
                row = row.substr(0, tab);
            }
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
    case View::All: return true;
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
        item.color = source.priority >= L'A' && source.priority <= L'H' ? source.priority - L'A' + 1 :
            source.priority >= L'a' && source.priority <= L'h' ? source.priority - L'a' + 1 : 0;
        item.text = source.title;
        item.file = source.file;
        item.path = source.path;
        item.anchor = source.anchor;
        item.status = source.status;
        item.checkbox = source.checkbox;
        item.priority = source.priority;
        item.tags = source.tags;
        item.scheduled = source.scheduled;
        item.deadline = source.deadline;
        item.closed = source.closed;
        items.push_back(std::move(item));
    }
    return items;
}

orgtasks::Item ToOrg(const Item& item) {
    orgtasks::Item source;
    source.title = item.text;
    source.file = item.file;
    source.path = item.path;
    source.anchor = item.anchor;
    source.status = item.status;
    source.checkbox = item.checkbox;
    source.priority = item.priority;
    source.done = item.mark == L'x';
    source.today = item.today;
    source.tags = item.tags;
    source.scheduled = item.scheduled;
    source.deadline = item.deadline;
    source.closed = item.closed;
    return source;
}

std::optional<Settings> ParseSettings(std::wstring_view stored) {
    Settings settings;
    std::size_t offset = 0;
    const auto enabled = Line(stored, offset);
    if (enabled.empty()) return std::nullopt;
    if (enabled == L"1") settings.enabled = true;
    else if (enabled != L"0") return std::nullopt;
    const auto folder = Line(stored, offset);
    if (offset > stored.size()) return std::nullopt;
    const auto filter = Line(stored, offset);
    settings.orgFolder = std::filesystem::path(folder);
    settings.filter = std::wstring(filter);
    int colorsRead = 0;
    while (offset <= stored.size()) {
        const auto value = Line(stored, offset);
        if (value.empty() && offset > stored.size()) break;
        if (value.empty()) continue;
        if (value.front() == L'!' && value.size() > 1 && value[1] == L'I') {
            settings.imageFolder = std::filesystem::path(std::wstring(value.substr(2)));
            continue;
        }
        unsigned parsed = 0;
        if (value.size() != 7 || value.front() != L'#' ||
            swscanf_s(value.data(), L"#%6x", &parsed) != 1) return std::nullopt;
        if (colorsRead >= 8) return std::nullopt;
        settings.colors[colorsRead++] = RGB((parsed >> 16) & 255, (parsed >> 8) & 255, parsed & 255);
    }
    if (settings.orgFolder.native().size() > 32767 || settings.filter.size() > 240) return std::nullopt;
    if (settings.imageFolder.native().size() > 32767) return std::nullopt;
    return settings;
}

std::wstring SerializeSettings(const Settings& settings) {
    std::wstring text = std::to_wstring(settings.enabled ? 1 : 0) + L"\r\n" +
        settings.orgFolder.native() + L"\r\n" + settings.filter;
    for (const auto color : settings.colors) {
        wchar_t value[12]{};
        swprintf_s(value, L"\r\n#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
        text += value;
    }
    if (!settings.imageFolder.empty()) {
        text += L"\r\n!I";
        text += settings.imageFolder.native();
    }
    return text;
}

COLORREF MarkerColor(const Settings& settings, const Item& item) {
    const int index = std::clamp(item.color, 1, 8) - 1;
    return settings.colors[index];
}

const wchar_t* MarkerName(int index) {
    static constexpr const wchar_t* names[]{
        L"\u5f85\u529e", L"\u8fdb\u884c\u4e2d", L"\u7a0d\u540e", L"\u5b8c\u6210", L"\u4fe1\u606f", L"\u5de5\u4f5c", L"\u601d\u8003", L"\u91cd\u8981"};
    return index >= 0 && index < 8 ? names[index] : L"";
}

}
