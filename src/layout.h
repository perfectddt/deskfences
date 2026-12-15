#pragma once
#include "drop_mode.h"

#include <windows.h>

#include "desktop_rule.h"

#include <array>
#include <filesystem>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace layout {
inline constexpr COLORREF systemFenceColor = 0xFFFFFFFF;
inline constexpr std::uint32_t minimumOpacity = 70;
inline constexpr std::uint32_t maximumOpacity = 100;
inline constexpr std::size_t maxFenceNameLength = 64;
inline constexpr std::uint32_t defaultIconSize = 24;
inline constexpr std::uint32_t maxIconSize = 96;

enum class Material : std::uint32_t { Acrylic, Mica, Solid };
enum class TitleAlignment : std::uint32_t { Left, Center, Right };
enum class TitleVisibility : std::uint32_t { Never, Hover, Always };
enum class Corners : std::uint32_t { Square, Rounded, Continuous };
enum class SortBy : std::uint32_t { None, Name, Size, Type, Created, Modified, Added, Opened };
enum class ItemView : std::uint32_t { List, Details, Tiles, Content };
enum class RollupMotion : std::uint32_t { Linear, EaseOut, EaseIn, Smooth };
enum class FenceType : std::uint32_t { Files, Todo };

struct ItemStyle {
    COLORREF color = systemFenceColor;
    COLORREF iconTint = systemFenceColor;
    std::uint32_t size = 13;
    bool bold = false;
    bool italic = false;
    std::wstring font;
};

struct Appearance {
    std::wstring name;
    COLORREF background = systemFenceColor;
    std::uint32_t opacity = maximumOpacity;
    std::uint32_t iconSize = defaultIconSize;
    COLORREF iconTint = systemFenceColor;
    bool fadeWhenIdle = false;
    Material material = Material::Acrylic;
    TitleAlignment titleAlignment = TitleAlignment::Center;
    TitleVisibility titleVisibility = TitleVisibility::Always;
    Corners corners = Corners::Rounded;
    std::uint32_t radius = 12;
    COLORREF titleColor = systemFenceColor;
    std::uint32_t titleSize = 15;
    bool titleBold = true;
    bool titleItalic = false;
    bool fullPath = false;
    bool expandOnHover = true;
    bool hideRollupHint = false;
    SortBy sortBy = SortBy::None;
    bool sortDescending = false;
    bool iconGrid = false;
    bool hideItems = false;
    std::uint32_t headerHeight = 0;
    COLORREF headerBackground = systemFenceColor;
    std::wstring titleFont;
    std::uint32_t headerOpacity = 100;
    std::uint32_t dividerWidth = 1;
    COLORREF dividerColor = systemFenceColor;
    ItemView itemView = ItemView::List;
    bool detailsPane = false;
    bool previewPane = false;
    bool hideExtensions = false;
    bool compactItems = false;
    // Pictures draw their own thumbnail instead of the shell icon. Off keeps every file an icon.
    bool imageThumbnails = false;
    ItemStyle referenceStyle{RGB(156,166,184),systemFenceColor,13,false,false,{}};
    ItemStyle managedStyle;
    ItemStyle desktopStyle;
    bool locked = false;
    files::DropMode ruleMode = files::DropMode::Reference;
    COLORREF headerHoverBackground = systemFenceColor;
    std::uint32_t headerHoverOpacity = 100;
    bool headerAtBottom = false;
    std::uint32_t rollupDuration = 180;
    std::uint32_t headerHoverDuration = 160;
    RollupMotion rollupMotion = RollupMotion::Smooth;
};

struct DisplayPlacement {
    std::uint64_t topology = 0;
    std::uint64_t display = 0;
    RECT relativeBounds{};
    std::uint32_t page = 0;
};

struct FenceState {
    RECT bounds{};
    std::vector<std::wstring> paths;
    std::wstring folder;
    desktop::RuleText rule;
    std::uint32_t tabGroup = 0;
    bool activeTab = false;
    std::uint32_t tabOrder = 0;
    std::uint32_t desktopPage = 0;
    std::vector<std::uint32_t> mirroredPages;
    std::vector<DisplayPlacement> placements;
    Appearance appearance;
    std::wstring managedFolder;
    std::vector<std::wstring> desktopItems;
    bool rolledUp = false;
    std::uint32_t scrollRow = 0;
    std::wstring portalFolder;
    bool maximized = false;
    bool minimized = false;
    FenceType type = FenceType::Files;
};

struct Session {
    bool fencesHidden = false;
    bool desktopMode = true;
    bool pinned = false;
};
using State = std::vector<FenceState>;
inline constexpr std::size_t maxFences = 32;
inline constexpr std::size_t maxReferences = 10000;
inline constexpr std::uint32_t pageCount = 64;
inline constexpr std::size_t maxDisplayProfiles = 8;

std::filesystem::path DefaultFile();
std::optional<State> Load(const std::filesystem::path& file);
std::optional<State> Load(const std::filesystem::path& file, Session& session);
bool Save(const std::filesystem::path& file, const State& state);
bool Save(const std::filesystem::path& file, const State& state, const Session& session);
void NormalizeTabs(State& state);
Appearance DeskBoxAppearance();
RECT FitToDisplay(RECT bounds);
}
