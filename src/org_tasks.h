#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace orgtasks {
struct Item {
    std::wstring title;
    std::wstring status;
    wchar_t priority = 0;
    bool done = false;
    bool today = false;
    bool checkbox = false;
    std::wstring file;
    std::filesystem::path path;
    std::vector<std::wstring> tags;
    std::wstring scheduled;
    std::wstring deadline;
    std::wstring closed;
    std::uint64_t anchor = 0;
};

struct ReadResult {
    std::vector<Item> items;
    bool missing = false;
    bool limited = false;
};

struct Edit {
    std::wstring title;
    std::wstring status;
    wchar_t priority = 0;
    std::vector<std::wstring> tags;
    std::wstring scheduled;
    std::wstring deadline;
    // When set, replaces the body section between the planning lines and the next
    // headline. When nullopt, the existing body is preserved verbatim.
    std::optional<std::wstring> body;
};

struct MoveTarget {
    std::filesystem::path file;
    std::uint64_t after = 0;
    bool asChild = false;
};

enum class Result { Ok, Missing, Changed, Rejected, WriteFailed };

// Reads TODO, NEXT, DONE, CNCL headlines and "- [ ]" checkboxes from .org files.
// An empty filter matches every task. Otherwise it accepts words (all required),
// "phrases", word|word, -word, and status:, priority:, tag:, file:, title:,
// deadline:, scheduled:, closed:. Dates accept today, ranges and comparisons.
// Each file is read on its own. A single file above 8 MB, or a folder that
// cannot be finished, is reported through ReadResult::limited.
ReadResult ReadFolder(const std::filesystem::path& folder, std::wstring_view filter);

// Parses a query once, then reuses it for in-memory filtering during a repaint.
class Matcher {
public:
    explicit Matcher(std::wstring_view filter);
    ~Matcher();
    Matcher(Matcher&&) noexcept;
    Matcher& operator=(Matcher&&) noexcept;
    Matcher(const Matcher&) = delete;
    Matcher& operator=(const Matcher&) = delete;
    bool Matches(const Item& item) const;

private:
    struct Parsed;
    std::unique_ptr<Parsed> parsed_;
};

// Reuses the same grammar without reading files again for every keystroke.
bool Matches(const Item& item, std::wstring_view filter);
// Writes one new headline at the end of the file, creating it when needed.
// Several lines become several headlines. The file must stay inside the folder.
Result Add(const std::filesystem::path& folder, const std::filesystem::path& file, std::wstring_view lines);

// Replaces the headline fields. Checking done writes DONE and a CLOSED stamp;
// clearing done restores TODO and removes CLOSED.
Result Update(const std::filesystem::path& folder, std::uint64_t anchor, const Edit& edit);

// Moves the headline and its subtree into the Org recycle bin, then removes it.
Result Remove(const std::filesystem::path& folder, std::uint64_t anchor);

// Moves the headline and its subtree after another headline, or under it as a child.
Result Move(const std::filesystem::path& folder, std::uint64_t anchor, const MoveTarget& target);

// Reads the headline's body: everything between the planning lines (DEADLINE:/
// SCHEDULED:/CLOSED:) and the next headline of the same or higher level. Includes
// :PROPERTIES:/:LOGBOOK: drawers verbatim. Returns nullopt when the anchor cannot
// be located (file changed or missing). The body is read on demand because the
// folder scan stays line-oriented and never holds whole files.
std::optional<std::wstring> ReadBody(const std::filesystem::path& folder, std::uint64_t anchor);
}
