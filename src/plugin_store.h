#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace plugins {
inline constexpr std::size_t maxManifestBytes = 16 * 1024;
inline constexpr std::size_t maxTextLength = 65536;
inline constexpr std::string_view bundledNotesId = "notes";
inline constexpr std::string_view bundledSearchId = "fence-search";
inline constexpr std::string_view todoPluginId = "todo";

enum class PanelKind { Text, FenceSearch, Todo };

struct Package {
    std::string id;
    std::wstring name;
    std::wstring description;
    unsigned version;
    PanelKind panel;
};

std::optional<Package> Parse(std::string_view manifest);
std::optional<std::string> ReadFile(const std::filesystem::path& file, std::size_t limit);

enum class InstallResult { Success, Invalid, ConfirmationNeeded, Older, WriteFailed };

class Store {
public:
    explicit Store(const std::filesystem::path& layoutFile);
    std::vector<Package> Installed() const;
    InstallResult Install(std::string_view content, bool replace = false) const;
    bool Uninstall(std::string_view id) const;
    bool Enabled(std::string_view id) const;
    bool SetEnabled(std::string_view id, bool enabled) const;
    std::optional<std::wstring> ReadText(std::string_view id) const;
    bool SaveText(std::string_view id, std::wstring_view text) const;
    // Notes are stored as UTF-8 lines: one leading marker byte, then the text.
    // ' ' is open, 'x' is done, '!' is important. Older plain text becomes one open note.
    std::optional<std::wstring> ReadNotes(std::string_view id) const;
    bool SaveNotes(std::string_view id, std::wstring_view notes) const;
    std::filesystem::path ConfigDirectory() const;
    std::filesystem::path Root() const;
    std::filesystem::path NotesFile() const;
    // A fence plugin's DLL lives here only after the user installs that plugin.
    std::filesystem::path ModuleFile(std::string_view id) const;

private:
    std::filesystem::path root_;
};
}
