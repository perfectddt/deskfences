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
        item.level = source.level;
        item.ancestors = source.ancestors;
        item.plain = source.plain;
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
    source.level = item.level;
    source.ancestors = item.ancestors;
    source.plain = item.plain;
    return source;
}

namespace {
bool Under(const Item& child, const Item& elder) {
    if (child.path != elder.path || child.level <= elder.level) return false;
    const auto slot = static_cast<std::size_t>(child.level - elder.level - 1);
    if (child.ancestors.size() < slot + 1 + elder.ancestors.size()) return false;
    if (child.ancestors[slot] != elder.text) return false;
    for (std::size_t index = 0; index < elder.ancestors.size(); ++index)
        if (child.ancestors[slot + 1 + index] != elder.ancestors[index]) return false;
    return true;
}
}

std::vector<TreePlace> PlaceTree(const std::vector<Item>& items, const std::vector<std::size_t>& order) {
    std::vector<TreePlace> places(order.size());
    for (std::size_t index = 0; index < order.size(); ++index) {
        if (order[index] >= items.size()) continue;
        const auto& child = items[order[index]];
        for (int earlier = static_cast<int>(index) - 1; earlier >= 0; --earlier) {
            if (order[static_cast<std::size_t>(earlier)] >= items.size()) continue;
            const auto& elder = items[order[static_cast<std::size_t>(earlier)]];
            if (elder.path != child.path) break;
            if (!Under(child, elder)) continue;
            places[index].parent = earlier;
            places[index].depth = places[static_cast<std::size_t>(earlier)].depth + 1;
            places[static_cast<std::size_t>(earlier)].branch = true;
            break;
        }
    }
    return places;
}

std::wstring TreeKey(const Item& item) {
    return item.path.wstring() + L"\n" + std::to_wstring(item.anchor) + L"\n" +
        (item.checkbox ? L"1" : L"0") + item.text;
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
        if (value.size() >= 2 && value.front() == L'!' &&
            (value[1] == L'I' || value[1] == L'E' || value[1] == L'B' || value[1] == L'P' ||
             value[1] == L'Q' || value[1] == L'R' || value[1] == L'S' || value[1] == L'U' ||
             value[1] == L'N' || value[1] == L'T' || value[1] == L'F')) {
            const auto body = value.substr(2);
            if (value[1] == L'I') settings.imageFolder = std::filesystem::path(std::wstring(body));
            else if (value[1] == L'E' && value.size() <= 482) settings.externalCommand = std::wstring(body);
            else if (value[1] == L'P') {
                if (body != L"F" && body != L"L") return std::nullopt;
                settings.placeUsesLast = body == L"L";
            } else if (value[1] == L'N') {
                if (body != L"0" && body != L"1") return std::nullopt;
                settings.plainHeadlines = body == L"1";
            } else if (value[1] == L'Q' || value[1] == L'S') {
                if (!ValidPlaceFile(body)) return std::nullopt;
                (value[1] == L'Q' ? settings.defaultFile : settings.lastFile) = std::wstring(body);
            } else if (value[1] == L'R' || value[1] == L'U') {
                int level = 0;
                std::wstring title;
                if (!ParsePlaceParent(body, level, title)) return std::nullopt;
                (value[1] == L'R' ? settings.defaultParent : settings.lastParent) = std::wstring(body);
            } else if (value[1] == L'B') {
                const auto first = body.find(L'|');
                const auto second = first == body.npos ? body.npos : body.find(L'|', first + 1);
                if (second == body.npos) return std::nullopt;
                const auto fill = body.substr(0, first);
                const auto ink = body.substr(first + 1, second - first - 1);
                const auto font = body.substr(second + 1);
                unsigned parsed = 0;
                if (!fill.empty()) {
                    if (fill.size() != 7 || swscanf_s(std::wstring(fill).c_str(), L"#%6x", &parsed) != 1)
                        return std::nullopt;
                    settings.hasButtonFill = true;
                    settings.buttonFill = RGB((parsed >> 16) & 255, (parsed >> 8) & 255, parsed & 255);
                }
                if (!ink.empty()) {
                    if (ink.size() != 7 || swscanf_s(std::wstring(ink).c_str(), L"#%6x", &parsed) != 1)
                        return std::nullopt;
                    settings.hasButtonText = true;
                    settings.buttonText = RGB((parsed >> 16) & 255, (parsed >> 8) & 255, parsed & 255);
                }
                if (font.size() >= 32) return std::nullopt;
                settings.buttonFont = std::wstring(font);
            } else if (value[1] == L'T' || value[1] == L'F') {
                const auto first = body.find(L'|');
                const auto second = first == body.npos ? body.npos : body.find(L'|', first + 1);
                if (second == body.npos) return std::nullopt;
                const auto ink = body.substr(0, first);
                const auto weight = body.substr(first + 1, second - first - 1);
                const auto font = body.substr(second + 1);
                if (font.size() >= 32) return std::nullopt;
                if (weight != L"0" && weight != L"1") return std::nullopt;
                COLORREF color = 0;
                bool hasColor = false;
                if (!ink.empty()) {
                    unsigned parsed = 0;
                    if (ink.size() != 7 || swscanf_s(std::wstring(ink).c_str(), L"#%6x", &parsed) != 1)
                        return std::nullopt;
                    hasColor = true;
                    color = RGB((parsed >> 16) & 255, (parsed >> 8) & 255, parsed & 255);
                }
                if (value[1] == L'T') {
                    settings.titleFont = std::wstring(font);
                    settings.titleBold = weight == L"1";
                    settings.hasTitleColor = hasColor;
                    settings.titleColor = color;
                } else {
                    settings.fileFont = std::wstring(font);
                    settings.fileBold = weight == L"1";
                    settings.hasFileColor = hasColor;
                    settings.fileColor = color;
                }
            }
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
    if (!settings.externalCommand.empty()) {
        text += L"\r\n!E";
        text += settings.externalCommand;
    }
    if (settings.hasButtonFill || settings.hasButtonText || !settings.buttonFont.empty()) {
        text += L"\r\n!B";
        wchar_t fill[12] = L"";
        wchar_t ink[12] = L"";
        if (settings.hasButtonFill)
            swprintf_s(fill, L"#%02X%02X%02X", GetRValue(settings.buttonFill), GetGValue(settings.buttonFill),
                GetBValue(settings.buttonFill));
        if (settings.hasButtonText)
            swprintf_s(ink, L"#%02X%02X%02X", GetRValue(settings.buttonText), GetGValue(settings.buttonText),
                GetBValue(settings.buttonText));
        text += fill;
        text += L'|';
        text += ink;
        text += L'|';
        text += settings.buttonFont;
    }
    text += settings.placeUsesLast ? L"\r\n!PL" : L"\r\n!PF";
    if (!settings.defaultFile.empty()) text += L"\r\n!Q" + settings.defaultFile;
    if (!settings.defaultParent.empty()) text += L"\r\n!R" + settings.defaultParent;
    if (!settings.lastFile.empty()) text += L"\r\n!S" + settings.lastFile;
    if (!settings.lastParent.empty()) text += L"\r\n!U" + settings.lastParent;
    if (settings.plainHeadlines) text += L"\r\n!N1";
    const auto style = [](const wchar_t* tag, std::wstring_view font, bool bold, bool hasColor, COLORREF color) {
        std::wstring line = L"\r\n";
        line += tag;
        if (hasColor) {
            wchar_t ink[12]{};
            swprintf_s(ink, L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
            line += ink;
        }
        line += bold ? L"|1|" : L"|0|";
        line += font;
        return line;
    };
    const bool titleStyled = !settings.titleFont.empty() || settings.titleBold || settings.hasTitleColor;
    const bool fileDefault = settings.fileFont == kDefaultFileFont && !settings.fileBold && !settings.hasFileColor;
    if (titleStyled) text += style(L"!T", settings.titleFont, settings.titleBold, settings.hasTitleColor, settings.titleColor);
    if (!fileDefault) text += style(L"!F", settings.fileFont, settings.fileBold, settings.hasFileColor, settings.fileColor);
    return text;
}

bool ValidPlaceFile(std::wstring_view name) {
    if (name.empty()) return true;
    if (name.size() > 240 || name.find_first_of(L":*?\"<>|") != name.npos) return false;
    const auto path = std::filesystem::path(name);
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& part : path) if (part == L"." || part == L"..") return false;
    auto extension = path.extension().wstring();
    for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
    return extension == L".org";
}

std::wstring PlaceParentKey(int level, std::wstring_view title) {
    if (level < 1 || level > 12 || title.empty() || title.find_first_of(L"\r\n") != title.npos) return {};
    return std::to_wstring(level) + L"\t" + std::wstring(title);
}

bool ParsePlaceParent(std::wstring_view key, int& level, std::wstring& title) {
    const auto tab = key.find(L'\t');
    if (tab == key.npos || tab == 0 || tab + 1 >= key.size() || key.size() > 420) return false;
    int parsed = 0;
    for (std::size_t index = 0; index < tab; ++index) {
        if (key[index] < L'0' || key[index] > L'9') return false;
        parsed = parsed * 10 + (key[index] - L'0');
    }
    if (parsed < 1 || parsed > 12) return false;
    level = parsed;
    title = std::wstring(key.substr(tab + 1));
    return title.find_first_of(L"\r\n") == title.npos;
}

bool ParentFromLabel(std::wstring_view label, int& level, std::wstring& title) {
    while (!label.empty() && (label.front() == L' ' || label.front() == L'　')) label.remove_prefix(1);
    if (label.size() < 5 || label.front() != L'H') return false;
    std::size_t index = 1;
    int parsed = 0;
    while (index < label.size() && label[index] >= L'0' && label[index] <= L'9') {
        parsed = parsed * 10 + (label[index] - L'0');
        ++index;
    }
    constexpr std::wstring_view marker = L" · ";
    if (parsed < 1 || parsed > 12 || !label.substr(index).starts_with(marker)) return false;
    title = std::wstring(label.substr(index + marker.size()));
    if (title.empty()) return false;
    level = parsed;
    return true;
}

namespace {
bool ImageFile(std::wstring_view path) {
    if (path.empty() || path.find(L'\n') != path.npos || path.find(L'\r') != path.npos) return false;
    const auto slash = path.find_last_of(L"/\\");
    const auto name = slash == path.npos ? path : path.substr(slash + 1);
    const auto dot = name.rfind(L'.');
    if (dot == name.npos || dot == 0 || dot + 1 >= name.size()) return false;
    const auto extension = name.substr(dot);
    for (const wchar_t* kind : {L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".webp"}) {
        const auto length = static_cast<int>(std::char_traits<wchar_t>::length(kind));
        if (CompareStringOrdinal(extension.data(), static_cast<int>(extension.size()), kind, length, TRUE) == CSTR_EQUAL)
            return true;
    }
    return false;
}
}

std::vector<ImageLink> ImageLinks(std::wstring_view text) {
    std::vector<ImageLink> links;
    constexpr std::wstring_view marker = L"[[file:";
    for (std::size_t at = 0; (at = text.find(marker, at)) != text.npos;) {
        const auto close = text.find(L"]]", at + marker.size());
        if (close == text.npos) break;
        auto inner = text.substr(at + marker.size(), close - (at + marker.size()));
        const auto described = inner.find(L"][");
        if (described != inner.npos) inner = inner.substr(0, described);
        while (!inner.empty() && (inner.front() == L' ' || inner.front() == L'\t')) inner.remove_prefix(1);
        while (!inner.empty() && (inner.back() == L' ' || inner.back() == L'\t')) inner.remove_suffix(1);
        if (ImageFile(inner)) {
            ImageLink link;
            link.link = std::wstring(inner);
            link.begin = at;
            link.end = close + 2;
            links.push_back(std::move(link));
        }
        at = close + 2;
    }
    return links;
}

std::wstring WithoutImageLink(std::wstring text, std::size_t index) {
    const auto links = ImageLinks(text);
    if (index >= links.size()) return text;
    const auto begin = links[index].begin;
    const auto end = links[index].end;
    const auto lineBreak = begin == 0 ? text.npos : text.rfind(L'\n', begin - 1);
    std::size_t lineBegin = lineBreak == text.npos ? 0 : lineBreak + 1;
    std::size_t lineEnd = text.find(L'\n', end);
    if (lineEnd == text.npos) lineEnd = text.size();
    const auto content = text.find_first_not_of(L" \t\r", lineBegin);
    const auto rest = text.find_first_not_of(L" \t\r", end);
    const bool wholeLine = content == begin && (rest == text.npos || rest >= lineEnd);
    if (!wholeLine) {
        text.erase(begin, end - begin);
        return text;
    }
    std::size_t removeEnd = lineEnd < text.size() ? lineEnd + 1 : text.size();
    if (removeEnd == text.size() && lineBegin > 0) {
        --lineBegin;
        if (lineBegin > 0 && text[lineBegin - 1] == L'\r') --lineBegin;
    }
    text.erase(lineBegin, removeEnd - lineBegin);
    return text;
}

PlacePreference ActivePlace(const Settings& settings) {
    PlacePreference place;
    // An empty file is inbox.org, so a remembered inbox must not fall through to the fixed place.
    if (settings.placeUsesLast) {
        place.file = settings.lastFile;
        place.parent = settings.lastParent;
    } else {
        place.file = settings.defaultFile;
        place.parent = settings.defaultParent;
    }
    return place;
}

std::wstring ExpandExternalCommand(std::wstring_view command, const std::filesystem::path& file, unsigned line) {
    const bool hasFile = command.find(L"{file}") != std::wstring_view::npos;
    const bool hasLine = command.find(L"{line}") != std::wstring_view::npos;
    std::wstring path = file.wstring();
    std::erase(path, L'"');
    const auto lineText = std::to_wstring(line ? line : 1);
    std::wstring result(command);
    const auto replaceAll = [](std::wstring& text, std::wstring_view key, std::wstring_view value) {
        for (std::size_t pos = 0; (pos = text.find(key, pos)) != std::wstring::npos; pos += value.size())
            text.replace(pos, key.size(), value);
    };
    replaceAll(result, L"{file}", path);
    replaceAll(result, L"{line}", lineText);
    replaceAll(result, L"{col}", L"1");
    if (!hasFile && !hasLine && !path.empty()) result += L" \"" + path + L":" + lineText + L"\"";
    return result;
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
