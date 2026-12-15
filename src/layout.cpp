#include "layout.h"
#include "storage.h"

#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <set>

namespace layout {
namespace {
constexpr std::array legacySignature{'D', 'F', 'L', '1'};
constexpr std::array multiSignature{'D', 'F', 'L', '2'};
constexpr std::array portalSignature{'D', 'F', 'L', '3'};
constexpr std::array ruleSignature{'D', 'F', 'L', '4'};
constexpr std::array tabsSignature{'D', 'F', 'L', '5'};
constexpr std::array orderSignature{'D', 'F', 'L', '6'};
constexpr std::array pageSignature{'D', 'F', 'L', '7'};
constexpr std::array placementSignature{'D', 'F', 'L', '8'};
constexpr std::array appearanceSignature{'D', 'F', 'L', '9'};
constexpr std::array iconsSignature{'D', 'F', 'L', 'A'};
constexpr std::array fadeSignature{'D', 'F', 'L', 'B'};
constexpr std::array materialSignature{'D', 'F', 'L', 'C'};
constexpr std::array presentationSignature{'D', 'F', 'L', 'D'};
constexpr std::array viewSignature{'D', 'F', 'L', 'E'};
constexpr std::array extendedViewSignature{'D', 'F', 'L', 'F'};
constexpr std::array managedSignature{'D', 'F', 'L', 'G'};
constexpr std::array itemStyleSignature{'D', 'F', 'L', 'H'};
constexpr std::array signature{'D', 'F', 'L', 'I'};
constexpr std::array sessionSignature{'D', 'F', 'L', 'J'};
constexpr std::array headerChromeSignature{'D', 'F', 'L', 'K'};
constexpr std::array headerShadeSignature{'D', 'F', 'L', 'L'};
constexpr std::array rollupMotionSignature{'D', 'F', 'L', 'M'};
constexpr std::array mirroredPagesSignature{'D', 'F', 'L', 'N'};
constexpr std::array fenceTypeSignature{'D', 'F', 'L', 'O'};
constexpr std::array thumbnailSignature{'D', 'F', 'L', 'P'};
constexpr std::uint32_t maxPath = 32767;
constexpr std::uintmax_t maxFileSize = 16 * 1024 * 1024;
constexpr std::uintmax_t placementSize = sizeof(std::uint64_t) * 2 + sizeof(RECT) + sizeof(std::uint32_t);

bool ValidBounds(const RECT& bounds) {
    const auto width = static_cast<std::int64_t>(bounds.right) - bounds.left;
    const auto height = static_cast<std::int64_t>(bounds.bottom) - bounds.top;
    return width > 0 && width <= 65535 && height > 0 && height <= 65535;
}

bool ValidManagedFolder(const std::wstring& value) {
    if (value.empty()) return true;
    const std::filesystem::path path(value);
    return value.size() <= maxPath && value.find(L'\0') == std::wstring::npos && path.is_absolute() &&
        path.has_filename() && path.filename() != L"." && path.filename() != L"..";
}

bool ValidPlacement(const DisplayPlacement& placement) {
    const auto& rect = placement.relativeBounds;
    return placement.topology != 0 && placement.display != 0 && placement.page < pageCount &&
           rect.left >= 0 && rect.top >= 0 && rect.right <= 65535 && rect.bottom <= 65535 &&
           ValidBounds(rect);
}

bool ValidAppearance(const Appearance& appearance) {
    const auto validItem = [](const ItemStyle& item) {
        return (item.color == systemFenceColor || item.color <= 0x00ffffff) &&
            (item.iconTint == systemFenceColor || item.iconTint <= 0x00ffffff) && item.size >= 8 && item.size <= 32 &&
            item.font.size() < LF_FACESIZE && std::none_of(item.font.begin(),item.font.end(),[](wchar_t ch) { return ch < 32; });
    };
    if (!validItem(appearance.referenceStyle) || !validItem(appearance.managedStyle) ||
        !validItem(appearance.desktopStyle)) return false;
    return appearance.name.size() <= maxFenceNameLength &&
        std::none_of(appearance.name.begin(), appearance.name.end(), [](wchar_t character) { return character < 32; }) &&
        (appearance.background == systemFenceColor || appearance.background <= 0x00FFFFFF) &&
        (appearance.iconTint == systemFenceColor || appearance.iconTint <= 0x00FFFFFF) &&
        appearance.iconSize >= 16 && appearance.iconSize <= maxIconSize &&
        appearance.opacity >= minimumOpacity && appearance.opacity <= maximumOpacity &&
        appearance.material <= Material::Solid && appearance.titleAlignment <= TitleAlignment::Right &&
        appearance.titleVisibility <= TitleVisibility::Always && appearance.corners <= Corners::Continuous &&
        appearance.radius <= 48 && appearance.titleSize >= 11 && appearance.titleSize <= 32 &&
        (appearance.titleColor == systemFenceColor || appearance.titleColor <= 0x00FFFFFF) &&
        appearance.sortBy <= SortBy::Opened && (appearance.headerHeight == 0 ||
            (appearance.headerHeight >= 24 && appearance.headerHeight <= 84)) &&
        (appearance.headerBackground == systemFenceColor || appearance.headerBackground <= 0x00FFFFFF) &&
        appearance.titleFont.size() < LF_FACESIZE && appearance.headerOpacity <= 100 && appearance.dividerWidth <= 8 &&
        (appearance.dividerColor == systemFenceColor || appearance.dividerColor <= 0x00FFFFFF) &&
        (appearance.headerHoverBackground == systemFenceColor || appearance.headerHoverBackground <= 0x00FFFFFF) &&
        appearance.headerHoverOpacity <= 100 && appearance.rollupDuration >= 40 && appearance.rollupDuration <= 1000 &&
        appearance.headerHoverDuration >= 40 && appearance.headerHoverDuration <= 1000 &&
        appearance.rollupMotion <= RollupMotion::Smooth &&
        appearance.itemView <= ItemView::Content &&
        std::none_of(appearance.titleFont.begin(), appearance.titleFont.end(), [](wchar_t ch) { return ch < 32; });
}

template<class T>
bool Read(std::istream& input, T& value) {
    return static_cast<bool>(input.read(reinterpret_cast<char*>(&value), sizeof(value)));
}

template<class T>
void Write(std::ostream& output, const T& value) {
    output.write(reinterpret_cast<const char*>(&value), sizeof(value));
}

bool ReadText(std::istream& input, std::wstring& text, bool allowEmpty) {
    std::uint32_t length{};
    if (!Read(input, length) || length > maxPath || (!allowEmpty && length == 0)) {
        return false;
    }
    text.resize(length);
    return static_cast<bool>(input.read(reinterpret_cast<char*>(text.data()), length * sizeof(wchar_t))) &&
           text.find(L'\0') == std::wstring::npos;
}

void WriteText(std::ostream& output, const std::wstring& text) {
    Write(output, static_cast<std::uint32_t>(text.size()));
    output.write(reinterpret_cast<const char*>(text.data()), text.size() * sizeof(wchar_t));
}

bool ReadFence(std::istream& input, FenceState& state, bool hasFolder, bool hasRule,
               bool hasTabs, bool hasTabOrder, bool hasPage, bool hasPlacements, bool hasAppearance,
               bool hasIcons, bool hasFade, bool hasMaterial, bool hasPresentation, bool hasView, bool hasExtendedView,
               bool hasManagedFolder, bool hasItemStyles, bool hasDesktopItems, bool hasSession,
               bool hasHeaderChrome, bool hasHeaderShade, bool hasRollupMotion, bool hasMirroredPages,
               bool hasFenceType, bool hasThumbnails) {
    std::uint32_t count{};
    if (!Read(input, state.bounds) || !ValidBounds(state.bounds) ||
        !Read(input, count) || count > maxReferences) {
        return false;
    }
    for (std::uint32_t index = 0; index < count; ++index) {
        std::wstring path;
        if (!ReadText(input, path, false)) {
            return false;
        }
        state.paths.push_back(std::move(path));
    }
    if (hasFolder && (!ReadText(input, state.folder, true) ||
        (!state.folder.empty() && (!state.paths.empty() ||
                                  !std::filesystem::path(state.folder).is_absolute())))) {
        return false;
    }
    if (hasRule && (!ReadText(input, state.rule.extensions, true) ||
        !ReadText(input, state.rule.keyword, true) ||
        state.rule.extensions.size() > desktop::ruleTextLimit ||
        state.rule.keyword.size() > desktop::ruleTextLimit ||
        (!state.folder.empty() && (!state.rule.extensions.empty() || !state.rule.keyword.empty())))) {
        return false;
    }
    std::uint32_t active = 0;
    if (hasTabs && (!Read(input, state.tabGroup) || state.tabGroup > maxFences ||
                    !Read(input, active) || active > 1)) {
        return false;
    }
    state.activeTab = active != 0;
    if (hasTabOrder && (!Read(input, state.tabOrder) || state.tabOrder >= maxFences)) {
        return false;
    }
    if (hasPage && (!Read(input, state.desktopPage) || state.desktopPage >= pageCount)) {
        return false;
    }
    if (hasPlacements) {
        if (!Read(input, count) || count > maxDisplayProfiles) return false;
        for (std::uint32_t index = 0; index < count; ++index) {
            DisplayPlacement placement;
            if (!Read(input, placement.topology) || !Read(input, placement.display) ||
                !Read(input, placement.relativeBounds) || !Read(input, placement.page) ||
                !ValidPlacement(placement)) {
                return false;
            }
            state.placements.push_back(placement);
        }
    }
    if (hasAppearance && (!ReadText(input, state.appearance.name, true) ||
        !Read(input, state.appearance.background) || !Read(input, state.appearance.opacity))) {
        return false;
    }
    if (hasIcons && (!Read(input, state.appearance.iconSize) || !Read(input, state.appearance.iconTint))) {
        return false;
    }
    std::uint32_t fade = 0;
    if (hasFade && (!Read(input, fade) || fade > 1)) return false;
    state.appearance.fadeWhenIdle = fade != 0;
    if (hasMaterial && !Read(input, state.appearance.material)) return false;
    if (hasPresentation) {
        auto& style = state.appearance;
        std::uint32_t flags = 0;
        if (!Read(input, style.titleAlignment) || !Read(input, style.titleVisibility) ||
            !Read(input, style.corners) || !Read(input, style.radius) || !Read(input, style.titleColor) ||
            !Read(input, style.titleSize) || !Read(input, style.sortBy) || !Read(input, flags) ||
            (flags & ~(hasView ? 255u : 63u))) return false;
        style.titleBold = (flags & 1) != 0;
        style.titleItalic = (flags & 2) != 0;
        style.fullPath = (flags & 4) != 0;
        style.expandOnHover = (flags & 8) != 0;
        style.hideRollupHint = (flags & 16) != 0;
        style.sortDescending = (flags & 32) != 0;
        style.iconGrid = (flags & 64) != 0;
        style.hideItems = (flags & 128) != 0;
        if (hasView && (!Read(input, style.headerHeight) || !Read(input, style.headerBackground) ||
                        !ReadText(input, style.titleFont, true))) return false;
        if (hasExtendedView) {
            std::uint32_t options = 0;
            if (!Read(input, style.headerOpacity) || !Read(input, style.dividerWidth) ||
                !Read(input, style.dividerColor) || !Read(input, style.itemView) ||
                !Read(input, options) || (options & ~(hasThumbnails ? 31u : 15u))) return false;
            style.detailsPane = (options & 1) != 0;
            style.previewPane = (options & 2) != 0;
            style.hideExtensions = (options & 4) != 0;
            style.compactItems = (options & 8) != 0;
            style.imageThumbnails = hasThumbnails && (options & 16) != 0;
        }
    }
    if (hasManagedFolder && (!ReadText(input,state.managedFolder,true) || !ValidManagedFolder(state.managedFolder))) return false;
    if (hasItemStyles) {
        for (auto* item : {&state.appearance.referenceStyle,&state.appearance.managedStyle}) {
            unsigned flags = 0;
            if (!Read(input,item->color) || !Read(input,item->iconTint) || !Read(input,item->size) ||
                !Read(input,flags) || flags > 3 || !ReadText(input,item->font,true)) return false;
            item->bold = flags & 1;
            item->italic = flags & 2;
        }
        unsigned flags = 0;
        if (!Read(input,flags) || flags > 5) return false;
        state.appearance.locked = flags & 1;
        state.appearance.ruleMode = (flags & 4) ? files::DropMode::Desktop :
            (flags & 2) ? files::DropMode::Reference : files::DropMode::Folder;
    }
    if (hasDesktopItems) {
        auto& item = state.appearance.desktopStyle;
        unsigned flags = 0;
        if (!Read(input,item.color) || !Read(input,item.iconTint) || !Read(input,item.size) ||
            !Read(input,flags) || flags > 3 || !ReadText(input,item.font,true) ||
            !Read(input,count) || count > state.paths.size()) return false;
        item.bold = (flags & 1) != 0;
        item.italic = (flags & 2) != 0;
        std::uint32_t previous = 0;
        for (std::uint32_t index = 0; index < count; ++index) {
            std::uint32_t row = 0;
            if (!Read(input,row) || row >= state.paths.size() || (index && row <= previous) ||
                !std::filesystem::path(state.paths[row]).is_absolute()) return false;
            state.desktopItems.push_back(state.paths[row]);
            previous = row;
        }
    } else {
        state.appearance.desktopStyle = state.appearance.managedStyle;
    }
    if (hasSession) {
        std::uint32_t rolled = 0, scroll = 0, window = 0;
        if (!Read(input, rolled) || rolled > 1 || !Read(input, scroll) || scroll > maxReferences ||
            !Read(input, window) || window > 3 || !ReadText(input, state.portalFolder, true) ||
            (!state.portalFolder.empty() && (state.folder.empty() ||
             !std::filesystem::path(state.portalFolder).is_absolute()))) return false;
        state.rolledUp = rolled != 0;
        state.scrollRow = scroll;
        state.minimized = (window & 1) != 0;
        state.maximized = (window & 2) != 0;
    }
    if (hasHeaderChrome) {
        std::uint32_t place = 0;
        if (!Read(input, state.appearance.headerHoverBackground) || !Read(input, state.appearance.headerHoverOpacity) ||
            !Read(input, place) || place > 1 || !Read(input, state.appearance.rollupDuration)) return false;
        state.appearance.headerAtBottom = place != 0;
        if (hasHeaderShade && !Read(input, state.appearance.headerHoverDuration)) return false;
        if (hasRollupMotion && !Read(input, state.appearance.rollupMotion)) return false;
    }
    if (hasMirroredPages) {
        std::uint32_t mirrors = 0;
        if (!Read(input, mirrors) || mirrors >= pageCount) return false;
        state.mirroredPages.reserve(mirrors);
        for (std::uint32_t index = 0; index < mirrors; ++index) {
            std::uint32_t page = 0;
            if (!Read(input, page) || page >= pageCount || page == state.desktopPage ||
                (!state.mirroredPages.empty() && page <= state.mirroredPages.back())) return false;
            state.mirroredPages.push_back(page);
        }
    }
    if (hasFenceType) {
        if (!Read(input, state.type) || state.type > FenceType::Todo) return false;
    }
    return ValidAppearance(state.appearance);
}
}

std::optional<State> Load(const std::filesystem::path& file) {
    Session unused;
    return Load(file, unused);
}

std::filesystem::path DefaultFile() {
    std::wstring executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length && length < executable.size()) {
        executable.resize(length);
        const auto folder = std::filesystem::path(executable).parent_path();
        std::error_code error;
        if (std::filesystem::is_regular_file(folder / L"DeskFences-Portable.txt", error)) {
            return folder / L"data" / L"layout.bin";
        }
    }

    PWSTR folder = nullptr;
    const auto result = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder);
    std::filesystem::path file;
    if (SUCCEEDED(result)) {
        file = std::filesystem::path(folder) / L"DeskFences" / L"layout.bin";
    }
    CoTaskMemFree(folder);
    return file;
}

std::optional<State> Load(const std::filesystem::path& file, Session& session) {
    session = {};
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > maxFileSize) {
        return std::nullopt;
    }
    std::ifstream input(file, std::ios::binary);
    std::array<char, sessionSignature.size()> header{};
    if (!Read(input, header)) {
        return std::nullopt;
    }
    std::uint32_t count = 1;
    const bool hasThumbnails = header == thumbnailSignature;
    const bool hasFenceType = hasThumbnails || header == fenceTypeSignature;
    const bool hasMirroredPages = hasFenceType || header == mirroredPagesSignature;
    const bool hasRollupMotion = hasMirroredPages || header == rollupMotionSignature;
    const bool hasHeaderShade = hasRollupMotion || header == headerShadeSignature;
    const bool hasHeaderChrome = hasHeaderShade || header == headerChromeSignature;
    const bool hasSession = hasHeaderChrome || header == sessionSignature;
    const bool hasItemStyles = hasSession || header == signature || header == itemStyleSignature;
    const bool hasDesktopItems = hasSession || header == signature;
    const bool hasManagedFolder = hasItemStyles || header == managedSignature;
    const bool hasExtendedView = hasManagedFolder || header == extendedViewSignature;
    const bool hasView = hasExtendedView || header == viewSignature;
    const bool hasPresentation = hasView || header == presentationSignature;
    const bool hasMaterial = hasPresentation || header == materialSignature;
    const bool hasFade = hasMaterial || header == fadeSignature;
    const bool hasIcons = hasFade || header == iconsSignature;
    const bool hasAppearance = hasIcons || header == appearanceSignature;
    const bool hasPlacements = hasAppearance || header == placementSignature;
    const bool hasPage = hasPlacements || header == pageSignature;
    const bool hasOrder = hasPage || header == orderSignature;
    const bool hasTabs = hasOrder || header == tabsSignature;
    const bool hasRule = hasTabs || header == ruleSignature;
    if (hasRule || header == portalSignature || header == multiSignature) {
        if (!Read(input, count) || count > maxFences || (count == 0 && !hasManagedFolder)) {
            return std::nullopt;
        }
        if (hasSession) {
            std::uint32_t flags = 0;
            if (!Read(input, flags) || flags > 7) return std::nullopt;
            session.fencesHidden = (flags & 1) != 0;
            session.desktopMode = (flags & 2) != 0;
            session.pinned = (flags & 4) != 0;
        }
    } else if (header != legacySignature) {
        return std::nullopt;
    }
    State state(count);
    for (auto& fence : state) {
        if (!ReadFence(input, fence, hasRule || header == portalSignature, hasRule,
                       hasTabs, hasOrder, hasPage, hasPlacements, hasAppearance, hasIcons,
                       hasFade, hasMaterial, hasPresentation, hasView, hasExtendedView, hasManagedFolder,
                       hasItemStyles, hasDesktopItems, hasSession, hasHeaderChrome, hasHeaderShade,
                       hasRollupMotion, hasMirroredPages, hasFenceType, hasThumbnails)) {
            return std::nullopt;
        }
    }
    if (input.peek() != std::char_traits<char>::eof() || input.bad()) {
        return std::nullopt;
    }
    NormalizeTabs(state);
    return state;
}

void NormalizeTabs(State& state) {
    std::array<std::vector<FenceState*>, maxFences + 1> groups{};
    for (auto& fence : state) {
        if (fence.tabGroup == 0 || fence.tabGroup > maxFences) {
            fence.tabGroup = 0;
            fence.activeTab = false;
            fence.tabOrder = 0;
        } else {
            groups[fence.tabGroup].push_back(&fence);
        }
    }
    for (auto& members : groups) {
        if (members.empty()) {
            continue;
        }
        if (members.size() == 1) {
            members.front()->tabGroup = 0;
            members.front()->activeTab = false;
            members.front()->tabOrder = 0;
            continue;
        }
        std::stable_sort(members.begin(), members.end(), [](const auto* left, const auto* right) {
            return left->tabOrder < right->tabOrder;
        });
        const auto selected = std::find_if(members.begin(), members.end(), [](const auto* item) {
            return item->activeTab;
        });
        const auto* active = selected == members.end() ? members.front() : *selected;
        const RECT bounds = active->bounds;
        const auto page = active->desktopPage;
        const auto mirrors = active->mirroredPages;
        const bool maximized = active->maximized;
        const bool minimized = active->minimized;
        for (std::size_t index = 0; index < members.size(); ++index) {
            members[index]->tabOrder = static_cast<std::uint32_t>(index);
            members[index]->activeTab = members[index] == active;
            members[index]->bounds = bounds;
            members[index]->desktopPage = page;
            members[index]->mirroredPages = mirrors;
            members[index]->maximized = maximized;
            members[index]->minimized = minimized;
            if (members[index] != active) members[index]->placements = active->placements;
        }
    }
}

bool Save(const std::filesystem::path& file, const State& state) {
    return Save(file, state, {});
}

bool Save(const std::filesystem::path& file, const State& state, const Session& session) {
    if (file.empty() || state.size() > maxFences) {
        return false;
    }
    std::uintmax_t size = sessionSignature.size() + sizeof(std::uint32_t) * 2;
    for (const auto& fence : state) {
        if (!ValidBounds(fence.bounds) || fence.paths.size() > maxReferences || fence.tabGroup > maxFences ||
            fence.tabOrder >= maxFences || fence.desktopPage >= pageCount ||
            fence.mirroredPages.size() >= pageCount ||
            std::adjacent_find(fence.mirroredPages.begin(), fence.mirroredPages.end(),
                [&fence](std::uint32_t left, std::uint32_t right) {
                    return left >= right || left == fence.desktopPage || left >= pageCount;
                }) != fence.mirroredPages.end() ||
            (!fence.mirroredPages.empty() && (fence.mirroredPages.back() == fence.desktopPage ||
                                              fence.mirroredPages.back() >= pageCount)) ||
            !ValidAppearance(fence.appearance) ||
            !ValidManagedFolder(fence.managedFolder) ||
            fence.placements.size() > maxDisplayProfiles ||
            std::any_of(fence.placements.begin(), fence.placements.end(),
                        [](const auto& placement) { return !ValidPlacement(placement); }) ||
            fence.folder.size() > maxPath || fence.folder.find(L'\0') != std::wstring::npos ||
            fence.portalFolder.size() > maxPath || fence.portalFolder.find(L'\0') != std::wstring::npos ||
            (!fence.portalFolder.empty() && (fence.folder.empty() ||
             !std::filesystem::path(fence.portalFolder).is_absolute())) ||
            fence.rule.extensions.size() > desktop::ruleTextLimit ||
            fence.rule.keyword.size() > desktop::ruleTextLimit ||
            fence.rule.extensions.find(L'\0') != std::wstring::npos ||
            fence.rule.keyword.find(L'\0') != std::wstring::npos ||
            (!fence.folder.empty() && (!fence.paths.empty() || !fence.rule.extensions.empty() ||
                                       !fence.rule.keyword.empty() ||
                                       !std::filesystem::path(fence.folder).is_absolute()))) {
            return false;
        }
        size += sizeof(std::uint32_t) + fence.managedFolder.size() * sizeof(wchar_t);
        size += sizeof(std::uint32_t)*17 + (fence.appearance.referenceStyle.font.size()+
            fence.appearance.managedStyle.font.size()+fence.appearance.desktopStyle.font.size())*sizeof(wchar_t);
        if (fence.desktopItems.size() > fence.paths.size()) return false;
        for (const auto& path : fence.desktopItems) {
            if (!std::filesystem::path(path).is_absolute() ||
                std::find(fence.paths.begin(), fence.paths.end(), path) == fence.paths.end()) return false;
        }
        size += sizeof(std::uint32_t) * fence.desktopItems.size();
        size += sizeof(std::uint32_t) * 3 + fence.portalFolder.size() * sizeof(wchar_t);
        size += sizeof(COLORREF) + sizeof(std::uint32_t) * 5;
        size += sizeof(std::uint32_t) * 1 + fence.mirroredPages.size() * sizeof(std::uint32_t);
        size += sizeof(std::uint32_t);
        size += sizeof(fence.bounds) + sizeof(std::uint32_t) * 9 + fence.placements.size() * placementSize +
            (fence.folder.size() + fence.rule.extensions.size() + fence.rule.keyword.size()) * sizeof(wchar_t);
        size += sizeof(std::uint32_t) * 18 + sizeof(COLORREF) * 5 +
            (fence.appearance.name.size() + fence.appearance.titleFont.size()) * sizeof(wchar_t);
        for (const auto& path : fence.paths) {
            if (path.empty() || path.size() > maxPath || path.find(L'\0') != std::wstring::npos) {
                return false;
            }
            size += sizeof(std::uint32_t) + path.size() * sizeof(wchar_t);
        }
    }
    if (size > maxFileSize) {
        return false;
    }

    return storage::WriteAtomically(file, [&state, session](std::ostream& output) {
        output.write(thumbnailSignature.data(), thumbnailSignature.size());
        Write(output, static_cast<std::uint32_t>(state.size()));
        Write(output, static_cast<std::uint32_t>((session.fencesHidden ? 1 : 0) |
            (session.desktopMode ? 2 : 0) | (session.pinned ? 4 : 0)));
        for (const auto& fence : state) {
            Write(output, fence.bounds);
            Write(output, static_cast<std::uint32_t>(fence.paths.size()));
            for (const auto& path : fence.paths) {
                WriteText(output, path);
            }
            WriteText(output, fence.folder);
            WriteText(output, fence.rule.extensions);
            WriteText(output, fence.rule.keyword);
            Write(output, fence.tabGroup);
            Write(output, static_cast<std::uint32_t>(fence.activeTab));
            Write(output, fence.tabOrder);
            Write(output, fence.desktopPage);
            Write(output, static_cast<std::uint32_t>(fence.placements.size()));
            for (const auto& placement : fence.placements) {
                Write(output, placement.topology);
                Write(output, placement.display);
                Write(output, placement.relativeBounds);
                Write(output, placement.page);
            }
            WriteText(output, fence.appearance.name);
            Write(output, fence.appearance.background);
            Write(output, fence.appearance.opacity);
            Write(output, fence.appearance.iconSize);
            Write(output, fence.appearance.iconTint);
            Write(output, static_cast<std::uint32_t>(fence.appearance.fadeWhenIdle));
            Write(output, fence.appearance.material);
            Write(output, fence.appearance.titleAlignment);
            Write(output, fence.appearance.titleVisibility);
            Write(output, fence.appearance.corners);
            Write(output, fence.appearance.radius);
            Write(output, fence.appearance.titleColor);
            Write(output, fence.appearance.titleSize);
            Write(output, fence.appearance.sortBy);
            Write(output, static_cast<std::uint32_t>((fence.appearance.titleBold ? 1 : 0) |
                (fence.appearance.titleItalic ? 2 : 0) | (fence.appearance.fullPath ? 4 : 0) |
                (fence.appearance.expandOnHover ? 8 : 0) | (fence.appearance.hideRollupHint ? 16 : 0) |
                (fence.appearance.sortDescending ? 32 : 0) | (fence.appearance.iconGrid ? 64 : 0) |
                (fence.appearance.hideItems ? 128 : 0)));
            Write(output, fence.appearance.headerHeight);
            Write(output, fence.appearance.headerBackground);
            WriteText(output, fence.appearance.titleFont);
            Write(output, fence.appearance.headerOpacity);
            Write(output, fence.appearance.dividerWidth);
            Write(output, fence.appearance.dividerColor);
            Write(output, fence.appearance.itemView);
            Write(output, static_cast<std::uint32_t>((fence.appearance.detailsPane ? 1 : 0) |
                (fence.appearance.previewPane ? 2 : 0) | (fence.appearance.hideExtensions ? 4 : 0) |
                (fence.appearance.compactItems ? 8 : 0) | (fence.appearance.imageThumbnails ? 16 : 0)));
            WriteText(output,fence.managedFolder);
            for (const auto* item : {&fence.appearance.referenceStyle,&fence.appearance.managedStyle}) {
                Write(output,item->color);
                Write(output,item->iconTint);
                Write(output,item->size);
                Write(output,static_cast<unsigned>((item->bold ? 1 : 0) | (item->italic ? 2 : 0)));
                WriteText(output,item->font);
            }
            const auto mode = fence.appearance.ruleMode;
            Write(output, (fence.appearance.locked ? 1u : 0u) |
                (mode == files::DropMode::Desktop ? 4u : mode == files::DropMode::Reference ? 2u : 0u));
            const auto& item = fence.appearance.desktopStyle;
            Write(output,item.color);
            Write(output,item.iconTint);
            Write(output,item.size);
            Write(output,static_cast<unsigned>((item.bold ? 1 : 0) | (item.italic ? 2 : 0)));
            WriteText(output,item.font);
            const std::set<std::wstring_view> desktopItems(fence.desktopItems.begin(), fence.desktopItems.end());
            std::vector<std::uint32_t> rows;
            for (std::uint32_t row = 0; row < fence.paths.size(); ++row) {
                if (desktopItems.contains(fence.paths[row])) rows.push_back(row);
            }
            Write(output,static_cast<std::uint32_t>(rows.size()));
            for (const auto row : rows) Write(output,row);
            Write(output, static_cast<std::uint32_t>(fence.rolledUp));
            Write(output, fence.scrollRow);
            Write(output, static_cast<std::uint32_t>((fence.minimized ? 1 : 0) | (fence.maximized ? 2 : 0)));
            WriteText(output, fence.portalFolder);
            Write(output, fence.appearance.headerHoverBackground);
            Write(output, fence.appearance.headerHoverOpacity);
            Write(output, static_cast<std::uint32_t>(fence.appearance.headerAtBottom));
            Write(output, fence.appearance.rollupDuration);
            Write(output, fence.appearance.headerHoverDuration);
            Write(output, fence.appearance.rollupMotion);
            Write(output, static_cast<std::uint32_t>(fence.mirroredPages.size()));
            for (const auto page : fence.mirroredPages) Write(output, page);
            Write(output, fence.type);
        }
    });
}

Appearance DeskBoxAppearance() {
    Appearance style;
    style.background = RGB(17,44,115);
    style.opacity = 95;
    style.iconSize = 40;
    style.iconGrid = true;
    style.titleAlignment = TitleAlignment::Left;
    style.titleBold = false;
    style.titleSize = 13;
    style.headerHeight = 36;
    style.hideExtensions = true;
    style.radius = 10;
    return style;
}

RECT FitToDisplay(RECT bounds) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &info)) {
        return bounds;
    }
    const RECT work = info.rcWork;
    const LONG width = std::min(bounds.right - bounds.left, work.right - work.left);
    const LONG height = std::min(bounds.bottom - bounds.top, work.bottom - work.top);
    const LONG x = std::clamp(bounds.left, work.left, work.right - width);
    const LONG y = std::clamp(bounds.top, work.top, work.bottom - height);
    return {x, y, x + width, y + height};
}
}
