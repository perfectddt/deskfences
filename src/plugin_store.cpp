#include "plugin_store.h"
#include "storage.h"

#include <algorithm>
#include <charconv>
#include <map>

namespace plugins {
namespace {
std::string_view Trim(std::string_view value) {
    const auto start = value.find_first_not_of(" \t\r");
    if (start == value.npos) return {};
    return value.substr(start, value.find_last_not_of(" \t\r") - start + 1);
}

bool ValidId(std::string_view id) {
    if (id.empty() || id.size() > 48 || id.front() == '-' || id.back() == '-') return false;
    return std::all_of(id.begin(), id.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-';
    });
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

std::optional<std::string> ToUtf8(std::wstring_view value) {
    if (value.empty()) return std::string();
    const int written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (written <= 0) return std::nullopt;
    std::string out(written, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), out.data(), written, nullptr, nullptr)) {
        return std::nullopt;
    }
    return out;
}

std::filesystem::path PathFor(const std::filesystem::path& root, const wchar_t* folder,
                              std::string_view id, const wchar_t* extension) {
    // The prefix also keeps Windows device names such as CON out of the path grammar.
    return root / folder / (L"plugin-" + std::wstring(id.begin(), id.end()) + extension);
}

bool RetireFile(const std::filesystem::path& file) {
    std::error_code error;
    if (!std::filesystem::exists(file, error)) return !error;
    std::filesystem::remove(file, error);
    if (!error) return true;
    // A loaded DLL cannot be deleted, but Windows still allows it to be renamed.
    auto retired = file;
    retired += L".retired";
    std::error_code cleanup;
    std::filesystem::remove(retired, cleanup);
    error.clear();
    std::filesystem::rename(file, retired, error);
    if (error) return false;
    std::filesystem::remove(retired, cleanup);
    return true;
}

bool SaveBytes(const std::filesystem::path& file, std::string_view content) {
    return storage::WriteAtomically(file, [content](std::ostream& output) {
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
    });
}

bool LabelValid(const std::wstring& text, std::size_t max) {
    return !text.empty() && text.size() <= max &&
           std::none_of(text.begin(), text.end(), [](wchar_t ch) { return ch < 32; });
}
}

std::optional<Package> Parse(std::string_view manifest) {
    if (manifest.size() > maxManifestBytes || manifest.find('\0') != manifest.npos) return std::nullopt;
    if (manifest.starts_with("\xef\xbb\xbf")) manifest.remove_prefix(3);
    std::map<std::string_view, std::string_view> fields;
    while (!manifest.empty()) {
        const auto newline = manifest.find('\n');
        const auto line = Trim(manifest.substr(0, newline));
        if (!line.empty() && !line.starts_with('#')) {
            const auto separator = line.find('=');
            if (separator == line.npos ||
                !fields.emplace(Trim(line.substr(0, separator)), Trim(line.substr(separator + 1))).second) {
                return std::nullopt;
            }
        }
        if (newline == manifest.npos) break;
        manifest.remove_prefix(newline + 1);
    }
    if (fields.size() != 6 || !fields.contains("id") || !fields.contains("name") ||
        !fields.contains("description") || !fields.contains("api") ||
        !fields.contains("version") || !fields.contains("panel")) return std::nullopt;
    const auto id = fields["id"];
    if (fields["api"] != "1" || !ValidId(id)) return std::nullopt;
    PanelKind panel = PanelKind::Text;
    if (id == bundledSearchId && fields["panel"] == "fence-search") {
        panel = PanelKind::FenceSearch;
    } else if (id == todoPluginId && fields["panel"] == "todo") {
        panel = PanelKind::Todo;
    } else if (fields["panel"] != "text") {
        return std::nullopt;
    }
    unsigned version = 0;
    const auto raw = fields["version"];
    const auto parsed = std::from_chars(raw.data(), raw.data() + raw.size(), version);
    if (parsed.ec != std::errc() || parsed.ptr != raw.data() + raw.size() || !version || version > 1000000) {
        return std::nullopt;
    }
    auto name = FromUtf8(fields["name"]);
    auto description = FromUtf8(fields["description"]);
    if (!name || !description || !LabelValid(*name, 64) || !LabelValid(*description, 192)) return std::nullopt;
    return Package{std::string(id), std::move(*name), std::move(*description), version, panel};
}

std::optional<std::string> ReadFile(const std::filesystem::path& file, std::size_t limit) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > limit) return std::nullopt;
    std::ifstream input(file, std::ios::binary);
    std::string data(static_cast<std::size_t>(size), '\0');
    if (!input.read(data.data(), static_cast<std::streamsize>(data.size())) ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) return std::nullopt;
    return data;
}

Store::Store(const std::filesystem::path& layoutFile) {
    if (!layoutFile.empty()) root_ = layoutFile.parent_path() / (layoutFile.stem().native() + L"-plugins");
}

std::vector<Package> Store::Installed() const {
    std::vector<Package> result;
    if (root_.empty()) return result;
    std::error_code error;
    std::filesystem::directory_iterator item(root_ / L"installed", error);
    const std::filesystem::directory_iterator end;
    while (!error && item != end) {
        if (item->path().extension() == L".ini") {
            const auto data = ReadFile(item->path(), maxManifestBytes);
            auto manifest = data ? Parse(*data) : std::nullopt;
            if (manifest &&
                PathFor(root_, L"installed", manifest->id, L".ini").filename() == item->path().filename()) {
                result.push_back(std::move(*manifest));
            }
        }
        item.increment(error);
    }
    return result;
}

InstallResult Store::Install(std::string_view content, bool replace) const {
    const auto package = Parse(content);
    if (!package) return InstallResult::Invalid;
    if (root_.empty()) return InstallResult::WriteFailed;
    const auto file = PathFor(root_, L"installed", package->id, L".ini");
    std::error_code error;
    if (std::filesystem::exists(file, error)) {
        const auto previous = ReadFile(file, maxManifestBytes);
        const auto manifest = previous ? Parse(*previous) : std::nullopt;
        if (manifest && package->version < manifest->version) return InstallResult::Older;
        if (!replace) return InstallResult::ConfirmationNeeded;
    }
    return !error && SaveBytes(file, content) ? InstallResult::Success : InstallResult::WriteFailed;
}

bool Store::Enabled(std::string_view id) const {
    if (root_.empty() || !ValidId(id)) return false;
    std::error_code error;
    return std::filesystem::is_regular_file(PathFor(root_, L"state", id, L".enabled"), error);
}

bool Store::SetEnabled(std::string_view id, bool enabled) const {
    if (root_.empty() || !ValidId(id)) return false;
    const auto file = PathFor(root_, L"state", id, L".enabled");
    if (enabled) return SaveBytes(file, "1");
    std::error_code error;
    std::filesystem::remove(file, error);
    return !error;
}

bool Store::Uninstall(std::string_view id) const {
    if (root_.empty() || !ValidId(id)) return false;
    std::error_code error;
    const auto module = PathFor(root_, L"modules", id, L".dll");
    if (std::filesystem::exists(module, error)) {
        if (!RetireFile(module)) return false;
    } else if (error) {
        return false;
    }
    if (!SetEnabled(id, false)) return false;
    error.clear();
    return std::filesystem::remove(PathFor(root_, L"installed", id, L".ini"), error) && !error;
}

std::optional<std::wstring> Store::ReadText(std::string_view id) const {
    if (root_.empty() || !ValidId(id)) return std::nullopt;
    const auto path = PathFor(root_, L"data", id, L".txt");
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return error ? std::nullopt : std::optional(std::wstring{});
    const auto data = ReadFile(path, maxTextLength * 4);
    if (!data || data->find('\0') != data->npos) return std::nullopt;
    auto text = FromUtf8(*data);
    if (!text || text->size() > maxTextLength) return std::nullopt;
    return text;
}

bool Store::SaveText(std::string_view id, std::wstring_view text) const {
    if (root_.empty() || !ValidId(id) || text.size() > maxTextLength || text.find(L'\0') != text.npos) return false;
    const auto bytes = ToUtf8(text);
    return bytes && SaveBytes(PathFor(root_, L"data", id, L".txt"), *bytes);
}

std::optional<std::wstring> Store::ReadNotes(std::string_view id) const {
    const auto text = ReadText(id);
    if (!text) return std::nullopt;
    bool legacy = false;
    for (std::size_t line = 0; line <= text->size();) {
        const auto end = text->find(L'\n', line);
        const auto row = text->substr(line, end == text->npos ? text->npos : end - line);
        const auto body = !row.empty() && row.back() == L'\r' ? row.substr(0, row.size() - 1) : row;
        if (!body.empty() && body.front() != L' ' && body.front() != L'x' && body.front() != L'!') legacy = true;
        if (end == text->npos) break;
        line = end + 1;
    }
    return legacy ? L" " + *text : *text;
}

std::filesystem::path Store::ConfigDirectory() const {
    return root_.parent_path();
}

std::filesystem::path Store::Root() const {
    return root_;
}

std::filesystem::path Store::NotesFile() const {
    return root_.empty() ? std::filesystem::path{} : PathFor(root_, L"data", bundledNotesId, L".txt");
}

std::filesystem::path Store::ModuleFile(std::string_view id) const {
    if (root_.empty() || !ValidId(id)) return {};
    return PathFor(root_, L"modules", id, L".dll");
}

bool Store::SaveNotes(std::string_view id, std::wstring_view notes) const {
    for (std::size_t line = 0; line <= notes.size();) {
        const auto end = notes.find(L'\n', line);
        const auto row = notes.substr(line, end == notes.npos ? notes.npos : end - line);
        const auto body = !row.empty() && row.back() == L'\r' ? row.substr(0, row.size() - 1) : row;
        if (!body.empty() && body.front() != L' ' && body.front() != L'x' && body.front() != L'!') return false;
        if (end == notes.npos) break;
        line = end + 1;
    }
    return SaveText(id, notes);
}
}
