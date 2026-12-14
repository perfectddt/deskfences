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
    // Where the entry sits in its file. A headline's level is its number of stars; a checkbox
    // is one below the headline it is under. The ancestors are the headlines above it, the
    // nearest first: the first one is its parent.
    int level = 1;
    std::vector<std::wstring> ancestors;
    // A headline with no TODO keyword. It is only present when the read asked for one.
    bool plain = false;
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
    // Write the headline with no TODO keyword. An empty status otherwise still becomes TODO.
    bool plain = false;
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
// level:2 takes an entry by its headline level, also >=2, <=2, >1, <3 and 2..3.
// parent:word takes the entries whose parent headline contains word, parent:none the
// ones with no headline above them; under:word any entry below such a headline.
// Each file is read on its own. A single file above 8 MB, or a folder that
// cannot be finished, is reported through ReadResult::limited.
// plainHeadlines also keeps a headline that has no TODO keyword, as its own row.
ReadResult ReadFolder(const std::filesystem::path& folder, std::wstring_view filter,
    bool plainHeadlines = false);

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

struct Headline {
    int level = 1;
    std::wstring title;
    // Low half is the 1-based line Locate uses. File id is not required.
    std::uint64_t anchor = 0;
};

// Every Org headline in one file, including headings with no TODO keyword.
std::vector<Headline> Headlines(const std::filesystem::path& folder, const std::filesystem::path& file);
// Relative paths of .org files under folder, sorted. inbox.org is included even when it does not exist yet.
std::vector<std::wstring> OrgFiles(const std::filesystem::path& folder);

// Appends one headline, its planning lines, and edit.body. The file must stay inside the folder.
// parent 0 appends a level-1 headline. Otherwise the new headline is inserted at the end of
// that headline's subtree, one level deeper.
Result AddEntry(const std::filesystem::path& folder, const std::filesystem::path& file,
    const Edit& edit, std::uint64_t parent = 0);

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

// The whole entry: the headline, its planning lines, and everything ReadBody returns,
// up to but not including the next headline of the same or higher level.
std::optional<std::wstring> ReadEntry(const std::filesystem::path& folder, std::uint64_t anchor);
// Drops one leading headline and the SCHEDULED/DEADLINE/CLOSED lines under it.
// Text that does not start with a headline is returned unchanged.
std::wstring TextBelowHeadline(std::wstring_view text);
// Turns bare LF into CRLF so a multiline edit control shows the original breaks.
std::wstring ForEditor(std::wstring text);
}
