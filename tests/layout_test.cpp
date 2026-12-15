#include "layout.h"
#include "snapshots.h"
#include "appearance.h"
#include "appearance_templates.h"
#include "wallpaper.h"
#include "ui_theme.h"

#include <objbase.h>

#include <fstream>
#include <iostream>
#include <iterator>

int main() {
    const auto file = std::filesystem::current_path() /
        (L"layout-test-" + std::to_wstring(GetCurrentProcessId()) + L".bin");
    const layout::FenceState first{{-1000, 50, -500, 350}, {L"D:\\资料\\项目.pdf", L"C:\\notes.txt"},
                                   {}, {}, 7, false, 1, 1, {}};
    const layout::FenceState second{{40, 60, 400, 400}, {L"C:\\other.txt"}, {}, {L"PDF", L"方案"},
                                    7, true, 0, 2, {}, {{12345, 55, {40, 60, 400, 400}, 2}},
                                    {L"工作资料", RGB(48, 64, 96), 85, 32, RGB(215, 120, 42), true,
                                     layout::Material::Mica, layout::TitleAlignment::Right,
                                     layout::TitleVisibility::Hover, layout::Corners::Continuous, 22,
                                     RGB(255, 212, 102), 21, false, true, true, false, true,
                                     layout::SortBy::Modified, true, true, true, 54, RGB(22, 50, 86), L"Arial",
                                     42, 3, RGB(50, 140, 200), layout::ItemView::Details, true, true, true, true}};
    const layout::FenceState portal{{120, 130, 500, 450}, {}, L"D:\\资料", {}, 0, false, 0, 0, {}, {},
                                    {}, {}, {}, false, 6, L"D:\\资料\\子目录", true, false};
    const layout::State original{first, second, portal};
    const auto check = [](bool result, const char* message) {
        if (!result) {
            std::cerr << message << '\n';
        }
        return result;
    };

    bool passed = check(!layout::Load(file), "Missing layout should be ignored.");
    const auto themeFile=file.parent_path()/(file.stem().native()+L"-ui-theme.bin");
    themes::Config theme{themes::Preset::Light,themes::PresetColors(themes::Preset::Light)};
    passed &= check(themes::Save(file,theme) && themes::Read(file).preset == themes::Preset::Light &&
        themes::Read(file).colors.canvas == theme.colors.canvas && !themes::Dark(),"Light settings themes must persist and apply.");
    theme.preset=themes::Preset::Custom;
    theme.colors.accent=RGB(160,80,200);
    theme.colors.field=RGB(23,45,67);
    passed &= check(themes::Save(file,theme) && themes::Read(file).colors.accent == RGB(160,80,200) &&
        themes::Read(file).colors.field == RGB(23,45,67),"Custom settings palette must round-trip.");
    theme.colors.accent=0xFF000000;
    passed &= check(!themes::Save(file,theme) && themes::Read(file).colors.accent == RGB(160,80,200),
        "Invalid theme saves must preserve the previous theme.");
    std::ofstream(themeFile,std::ios::binary | std::ios::trunc).write("BAD",3);
    themes::Load(file);
    passed &= check(themes::Current().preset == themes::Preset::DeskBox && themes::Dark(),
        "A truncated settings theme must load the built-in default.");
    std::filesystem::remove(themeFile);
    auto templates = presets::Load(file);
    passed &= check(templates.size() == 1 && templates.front().file.empty() &&
        templates.front().style.iconGrid && templates.front().style.hideExtensions,
        "The built-in DeskBox template must be available without a saved template file.");
    auto templateStyle = layout::DeskBoxAppearance();
    templateStyle.referenceStyle.font = L"Arial";
    templateStyle.referenceStyle.color = RGB(120,130,140);
    passed &= check(presets::Save(file,L"测试模板",templateStyle),"Could not save an appearance template.");
    templates = presets::Load(file);
    passed &= check(templates.size() == 2 && templates.back().name == L"测试模板" &&
        templates.back().style.referenceStyle.font == L"Arial" &&
        templates.back().style.referenceStyle.color == RGB(120,130,140),
        "Named templates must preserve the complete item style.");
    templateStyle.opacity = 80;
    passed &= check(presets::Save(file,L" 测试模板 ",templateStyle) &&
        !presets::Save(file,L"DeskBox 初始样式",templateStyle) &&
        !presets::Save(file,L" ",templateStyle),"Template names or built-in protection failed.");
    templates = presets::Load(file);
    passed &= check(templates.size() == 2 && templates.back().style.opacity == 80,
        "Saving a template with the same name must replace its existing content.");
    for (const auto& item : templates) if (!item.file.empty()) {
        std::filesystem::remove(item.file);
        std::filesystem::remove(item.file.parent_path());
    }
    passed &= check(layout::Save(file,{}) && layout::Load(file) && layout::Load(file)->empty(),
        "Dissolving the last fence must preserve an empty layout.");
    std::filesystem::remove(file);
    passed &= check(appearance::IdleOpacity(100) == 40 && appearance::IdleOpacity(85) == 34 &&
                    appearance::FadeOpacity(100, 40, 0) == 100 &&
                    appearance::FadeOpacity(100, 40, appearance::fadeDuration / 2) == 70 &&
                    appearance::FadeOpacity(100, 40, appearance::fadeDuration) == 40 &&
                    appearance::FadeOpacity(40, 100, appearance::fadeDuration * 2) == 100,
                    "Idle opacity interpolation failed.");
    const auto bitmap = std::filesystem::path(file).replace_extension(L".bmp");
    {
        BITMAPFILEHEADER header{};
        header.bfType = 0x4D42;
        header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER);
        header.bfSize = header.bfOffBits + 8;
        BITMAPINFOHEADER info{};
        info.biSize = sizeof(info);
        info.biWidth = 2;
        info.biHeight = 1;
        info.biPlanes = 1;
        info.biBitCount = 24;
        const unsigned char pixels[]{0, 0, 255, 0, 255, 0, 0, 0};
        std::ofstream output(bitmap, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(&header), sizeof(header));
        output.write(reinterpret_cast<const char*>(&info), sizeof(info));
        output.write(reinterpret_cast<const char*>(pixels), sizeof(pixels));
    }
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto image = SUCCEEDED(apartment) ? wallpaper::Decode(bitmap, RGB(0, 0, 0)) : std::nullopt;
    if (SUCCEEDED(apartment)) CoUninitialize();
    passed &= check(image && image->width == 2 && image->height == 1 &&
                    image->At({0, 0}) == RGB(255, 0, 0) && image->At({1, 0}) == RGB(0, 255, 0),
                    "Wallpaper decoder did not preserve the test colors.");
    if (image) {
        const RECT viewport{0, 0, 200, 200};
        const auto preview = wallpaper::FitPreview(viewport, *image);
        const auto red = wallpaper::ImagePoint(preview, *image, {50, 100});
        const auto green = wallpaper::ImagePoint(preview, *image, {150, 100});
        passed &= check(preview.top == 50 && preview.bottom == 150 && red && green &&
                        image->At(*red) == RGB(255, 0, 0) && image->At(*green) == RGB(0, 255, 0) &&
                        !wallpaper::ImagePoint(preview, *image, {50, 20}),
                        "Wallpaper preview did not map clicks to pixels or reject the frame margin.");
    }
    std::error_code bitmapError;
    std::filesystem::remove(bitmap, bitmapError);
    passed &= check(appearance::ParseBackground(L"#304060") == RGB(48, 64, 96) &&
                    appearance::ParseBackground(L"AbCdEf") == RGB(171, 205, 239) &&
                    appearance::ParseBackground(L"") == layout::systemFenceColor &&
                    !appearance::ParseBackground(L"#XYZ123") && !appearance::ParseBackground(L"#1234") &&
                    appearance::TextColor(RGB(48, 64, 96)) == RGB(255, 255, 255) &&
                    appearance::TextColor(RGB(230, 230, 230)) == RGB(0, 0, 0),
                    "Appearance hex parsing or foreground contrast failed.");
    const auto namedSnapshot = snapshots::FileForName(file, L"中文快照");
    passed &= check(namedSnapshot && !snapshots::FileForName(file, L"..\\other") &&
                    !snapshots::FileForName(file, L"bad:name") && !snapshots::FileForName(file, L"name."),
                    "Snapshot names should stay inside the snapshot directory.");
    if (namedSnapshot) {
        passed &= check(layout::Save(*namedSnapshot, original) && !std::filesystem::exists(file),
                        "Saving a snapshot should not modify the active layout.");
        passed &= check(snapshots::SaveRecovery(file, original), "Recovery snapshot save failed.");
        std::size_t valid = 0;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(namedSnapshot->parent_path(), error)) {
            if (const auto state = layout::Load(entry.path()); state && state->size() == 3) {
                ++valid;
            }
            std::filesystem::remove(entry.path(), error);
        }
        passed &= check(valid == 2, "Named and recovery snapshots should both be readable.");
        std::filesystem::remove(namedSnapshot->parent_path(), error);
    }
    auto remembered = original;
    remembered[0].rolledUp = true;
    remembered[0].scrollRow = 3;
    remembered[1].scrollRow = 4;
    passed &= check(layout::Save(file, remembered, {true, false, true}), "Initial save failed.");
    layout::Session session;
    const auto saved = layout::Load(file, session);
    passed &= check(saved && saved->size() == 3 && session.fencesHidden && !session.desktopMode && session.pinned &&
                    EqualRect(&(*saved)[0].bounds, &second.bounds) &&
                    EqualRect(&(*saved)[1].bounds, &second.bounds) &&
                    (*saved)[0].tabGroup == 7 && !(*saved)[0].activeTab &&
                    (*saved)[1].tabGroup == 7 && (*saved)[1].activeTab &&
                    (*saved)[0].tabOrder == 1 && (*saved)[1].tabOrder == 0 &&
                    (*saved)[0].desktopPage == 2 && (*saved)[1].desktopPage == 2 &&
                    (*saved)[0].rolledUp && !(*saved)[1].rolledUp &&
                    (*saved)[0].scrollRow == 3 && (*saved)[1].scrollRow == 4 &&
                    (*saved)[2].portalFolder == L"D:\\资料\\子目录" && (*saved)[2].scrollRow == 6 &&
                    (*saved)[2].maximized && !(*saved)[2].minimized &&
                    (*saved)[0].placements.size() == 1 && (*saved)[1].placements.size() == 1 &&
                    (*saved)[0].placements.front().topology == 12345 &&
                    (*saved)[0].placements.front().display == 55 &&
                    (*saved)[0].placements.front().page == 2 &&
                    (*saved)[0].appearance.name.empty() &&
                    (*saved)[1].appearance.name == L"工作资料" &&
                    (*saved)[1].appearance.background == RGB(48, 64, 96) &&
                    (*saved)[1].appearance.opacity == 85 &&
                    (*saved)[1].appearance.iconSize == 32 &&
                    (*saved)[1].appearance.iconTint == RGB(215, 120, 42) &&
                    (*saved)[1].appearance.fadeWhenIdle && !(*saved)[0].appearance.fadeWhenIdle &&
                    (*saved)[1].appearance.material == layout::Material::Mica &&
                    (*saved)[0].appearance.material == layout::Material::Acrylic &&
                    (*saved)[1].appearance.titleAlignment == layout::TitleAlignment::Right &&
                    (*saved)[1].appearance.titleVisibility == layout::TitleVisibility::Hover &&
                    (*saved)[1].appearance.corners == layout::Corners::Continuous && (*saved)[1].appearance.radius == 22 &&
                    (*saved)[1].appearance.titleColor == RGB(255, 212, 102) && (*saved)[1].appearance.titleSize == 21 &&
                    !(*saved)[1].appearance.titleBold && (*saved)[1].appearance.titleItalic && (*saved)[1].appearance.fullPath &&
                    !(*saved)[1].appearance.expandOnHover && (*saved)[1].appearance.hideRollupHint &&
                    (*saved)[1].appearance.sortBy == layout::SortBy::Modified && (*saved)[1].appearance.sortDescending &&
                    (*saved)[1].appearance.iconGrid && (*saved)[1].appearance.hideItems &&
                    (*saved)[1].appearance.headerHeight == 54 && (*saved)[1].appearance.headerBackground == RGB(22, 50, 86) &&
                    (*saved)[1].appearance.titleFont == L"Arial" &&
                    (*saved)[1].appearance.headerOpacity == 42 && (*saved)[1].appearance.dividerWidth == 3 &&
                    (*saved)[1].appearance.headerHoverOpacity == 100 && !(*saved)[1].appearance.headerAtBottom &&
                    (*saved)[1].appearance.rollupDuration == 180 &&
                    (*saved)[1].appearance.headerHoverDuration == 160 &&
                    (*saved)[1].appearance.rollupMotion == layout::RollupMotion::Smooth &&
                    (*saved)[0].mirroredPages.empty() && (*saved)[1].mirroredPages.empty() &&
                    (*saved)[1].appearance.dividerColor == RGB(50, 140, 200) && (*saved)[1].appearance.detailsPane &&
                    (*saved)[1].appearance.previewPane && (*saved)[1].appearance.hideExtensions &&
                    (*saved)[1].appearance.compactItems && (*saved)[1].appearance.itemView == layout::ItemView::Details &&
                    (*saved)[0].paths == first.paths && (*saved)[1].paths == second.paths &&
                    (*saved)[1].rule.extensions == L"PDF" && (*saved)[1].rule.keyword == L"方案" &&
                    (*saved)[2].folder == portal.folder && (*saved)[2].paths.empty(),
                    "Fence layouts or Unicode paths did not round-trip.");

    layout::State changed = original;
    changed.front().managedFolder = L"C:\\DeskFences\\data\\layout-files\\fence-1";
    changed.front().tabGroup = 0;
    changed.front().desktopPage = 12;
    changed.front().mirroredPages = {1, 4};
    passed &= check(layout::Save(file,changed),"Managed storage layout save failed.");
    const auto managed = layout::Load(file);
    passed &= check(managed && managed->front().managedFolder == changed.front().managedFolder &&
        managed->front().desktopPage == 12 && managed->front().mirroredPages == changed.front().mirroredPages,
        "Managed folders, desktop pages, and mirrored pages must round-trip.");
    changed.front().appearance.referenceStyle = {RGB(130,140,150),RGB(80,90,100),22,true,true,L"Arial"};
    changed.front().appearance.managedStyle = {RGB(230,240,250),RGB(50,60,70),18,false,true,L"Segoe UI"};
    changed.front().appearance.desktopStyle = {RGB(123,45,67),RGB(12,34,56),17,true,false,L"Consolas"};
    changed.front().desktopItems = {changed.front().paths.front()};
    changed.front().appearance.ruleMode = files::DropMode::Desktop;
    changed.front().appearance.locked = true;
    passed &= check(layout::Save(file,changed),"Item styles could not be saved.");
    const auto styled = layout::Load(file);
    passed &= check(styled && styled->front().appearance.referenceStyle.color == RGB(130,140,150) &&
        styled->front().appearance.referenceStyle.iconTint == RGB(80,90,100) &&
        styled->front().appearance.referenceStyle.size == 22 && styled->front().appearance.referenceStyle.bold &&
        styled->front().appearance.referenceStyle.italic && styled->front().appearance.referenceStyle.font == L"Arial" &&
        styled->front().appearance.managedStyle.font == L"Segoe UI" && styled->front().appearance.locked &&
        styled->front().appearance.desktopStyle.font == L"Consolas" &&
        styled->front().appearance.desktopStyle.color == RGB(123,45,67) &&
        styled->front().desktopItems == changed.front().desktopItems &&
        styled->front().appearance.ruleMode == files::DropMode::Desktop,"Item styles and rule transfer mode must round-trip.");
    changed.front().appearance.imageThumbnails = true;
    const auto thumbnails = layout::Save(file, changed) ? layout::Load(file) : std::nullopt;
    passed &= check(thumbnails && thumbnails->front().appearance.imageThumbnails,
        "Image thumbnails must round-trip.");
    changed.front().appearance.imageThumbnails = false;
    passed &= check(layout::Save(file, changed), "Could not clear image thumbnails.");
    {
        std::fstream legacy(file, std::ios::binary | std::ios::in | std::ios::out);
        legacy.write("DFLO", 4);
    }
    const auto withoutThumbnails = layout::Load(file);
    passed &= check(withoutThumbnails && !withoutThumbnails->front().appearance.imageThumbnails,
        "Older layouts keep icons instead of thumbnails.");
    changed = original;
    changed.resize(1);
    changed.front().paths.clear();
    passed &= check(layout::Save(file, changed), "Could not replace an existing layout.");
    const auto replaced = layout::Load(file);
    passed &= check(replaced && replaced->size() == 1 && replaced->front().paths.empty() &&
                    replaced->front().tabGroup == 0 && !replaced->front().activeTab,
                    "Removed fences or references came back.");

    auto invalid = changed;
    invalid.front().bounds.right = invalid.front().bounds.left;
    passed &= check(!layout::Save(file, invalid) && layout::Load(file).has_value(),
                    "Invalid save should preserve the previous layout.");
    invalid = changed;
    invalid.front().appearance.opacity = layout::minimumOpacity - 1;
    passed &= check(!layout::Save(file, invalid) && layout::Load(file).has_value(),
                    "Invalid appearance should preserve the previous layout.");

    passed &= check(layout::Save(file, {first}), "Could not prepare the legacy fixture.");
    std::ifstream input(file, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(input), {}};
    input.close();
    // Drop the session flags and each fence's session, header, shade, motion, mirror, and type tail.
    if (bytes.size() > 12) bytes.erase(bytes.begin() + 8, bytes.begin() + 12);
    bytes.resize(bytes.size() - 12 * sizeof(std::uint32_t));
    const std::string itemStyle = std::string("DFLI") + bytes.substr(4);
    {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLI", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 4);
    }
    const auto beforeSession = layout::Load(file);
    passed &= check(beforeSession && beforeSession->front().paths == first.paths &&
        !beforeSession->front().rolledUp && beforeSession->front().scrollRow == 0 &&
        beforeSession->front().portalFolder.empty() && !beforeSession->front().maximized,
        "DFLI profiles must keep their paths and start without saved view state.");
    bytes = itemStyle;
    // Remove the desktop style and empty membership list to check DFLH.
    bytes.resize(bytes.size() - 6 * sizeof(std::uint32_t));
    {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLH", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 4);
    }
    const auto beforeDesktopItems = layout::Load(file);
    passed &= check(beforeDesktopItems && beforeDesktopItems->front().paths == first.paths &&
        beforeDesktopItems->front().desktopItems.empty() &&
        beforeDesktopItems->front().appearance.desktopStyle.size == first.appearance.managedStyle.size,
        "DFLH profiles must keep their paths and load without desktop items.");
    // Default item styles use eleven DWORDs, including the two empty font lengths.
    bytes.resize(bytes.size() - 11 * sizeof(std::uint32_t));
    {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLG", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 4);
    }
    const auto beforeItemStyles = layout::Load(file);
    passed &= check(beforeItemStyles && beforeItemStyles->front().paths == first.paths &&
        beforeItemStyles->front().appearance.ruleMode == files::DropMode::Reference &&
        beforeItemStyles->front().appearance.referenceStyle.color == RGB(156,166,184),
        "DFLG profiles must retain their paths and adopt the reference style defaults.");
    // Remove the empty managed-folder field to reconstruct the previous format.
    bytes.resize(bytes.size() - sizeof(std::uint32_t));
    if (bytes.size() > 20) {
        bytes.resize(bytes.size() - 5 * sizeof(std::uint32_t));
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLE", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 4);
    }
    const auto beforeExtended = layout::Load(file);
    passed &= check(beforeExtended && beforeExtended->front().appearance.headerOpacity == 100 &&
                    beforeExtended->front().appearance.dividerWidth == 1,
                    "DFLE profiles should keep an opaque header and default divider.");
    if (bytes.size() > 44) {
        bytes.resize(bytes.size() - 11 * sizeof(std::uint32_t));
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLC", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 4);
    }
    const auto beforePresentation = layout::Load(file);
    passed &= check(beforePresentation && beforePresentation->front().appearance.expandOnHover &&
                    beforePresentation->front().appearance.titleAlignment == layout::TitleAlignment::Center,
                    "Old appearance profiles should adopt the presentation defaults.");
    if (bytes.size() > 4) {
        bytes.resize(bytes.size() - sizeof(std::uint32_t));
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLB", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 4);
    }
    const auto beforeMaterial = layout::Load(file);
    passed &= check(beforeMaterial && beforeMaterial->size() == 1 &&
                    beforeMaterial->front().appearance.material == layout::Material::Acrylic,
                    "Previous layouts should load with the default material.");
    if (bytes.size() > 64) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL1", 4);
        legacy.write(bytes.data() + 8, bytes.size() - 64);
    }
    const auto migrated = layout::Load(file);
    passed &= check(migrated && migrated->size() == 1 && migrated->front().paths == first.paths &&
                    EqualRect(&migrated->front().bounds, &first.bounds), "Legacy fence did not migrate.");

    if (bytes.size() > 60) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL2", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 60);
    }
    const auto migratedMulti = layout::Load(file);
    passed &= check(migratedMulti && migratedMulti->size() == 1 &&
                    migratedMulti->front().paths == first.paths && migratedMulti->front().folder.empty(),
                    "Previous multi-fence layout did not migrate.");

    if (bytes.size() > 56) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL3", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 56);
    }
    const auto beforeRules = layout::Load(file);
    passed &= check(beforeRules && beforeRules->size() == 1 &&
                    beforeRules->front().paths == first.paths && beforeRules->front().rule.keyword.empty(),
                    "Previous portal-era layout did not migrate.");

    if (bytes.size() > 48) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL4", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 48);
    }
    const auto beforeTabs = layout::Load(file);
    passed &= check(beforeTabs && beforeTabs->size() == 1 &&
                    beforeTabs->front().paths == first.paths && beforeTabs->front().tabGroup == 0,
                    "Previous rule-era layout did not migrate.");

    if (bytes.size() > 40) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL5", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 40);
    }
    const auto beforeOrder = layout::Load(file);
    passed &= check(beforeOrder && beforeOrder->size() == 1 &&
                    beforeOrder->front().paths == first.paths && beforeOrder->front().tabOrder == 0,
                    "Previous tab layout did not migrate.");

    if (bytes.size() > 36) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL6", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 36);
    }
    const auto beforePages = layout::Load(file);
    passed &= check(beforePages && beforePages->size() == 1 &&
                    beforePages->front().paths == first.paths && beforePages->front().desktopPage == 0,
                    "Previous ordered-tab layout did not migrate to page one.");

    if (bytes.size() > 44) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL7", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 32);
    }
    const auto beforeProfiles = layout::Load(file);
    passed &= check(beforeProfiles && beforeProfiles->size() == 1 &&
                    beforeProfiles->front().desktopPage == first.desktopPage &&
                    beforeProfiles->front().placements.empty(), "Previous page layout did not migrate.");

    if (bytes.size() > 28) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL8", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 28);
    }
    const auto beforeAppearance = layout::Load(file);
    passed &= check(beforeAppearance && beforeAppearance->size() == 1 &&
                    beforeAppearance->front().appearance.name.empty() &&
                    beforeAppearance->front().appearance.background == layout::systemFenceColor &&
                    beforeAppearance->front().appearance.opacity == 100,
                    "Previous display profile layout did not keep the default appearance.");

    if (bytes.size() > 16) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFL9", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 16);
    }
    const auto beforeIcons = layout::Load(file);
    passed &= check(beforeIcons && beforeIcons->size() == 1 &&
                    beforeIcons->front().appearance.iconSize == layout::defaultIconSize &&
                    beforeIcons->front().appearance.iconTint == layout::systemFenceColor,
                    "Previous appearance layout did not take the default icon style.");

    if (bytes.size() > 8) {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy.write("DFLA", 4);
        legacy.write(bytes.data() + 4, bytes.size() - 8);
    }
    const auto beforeFade = layout::Load(file);
    passed &= check(beforeFade && beforeFade->size() == 1 && !beforeFade->front().appearance.fadeWhenIdle,
                    "Previous layouts should stay unfaded by default.");

    std::ofstream(file, std::ios::binary | std::ios::trunc).write("DFLF", 4);
    passed &= check(!layout::Load(file), "Truncated layout should be ignored.");
    std::error_code error;
    std::filesystem::remove(file, error);
    return passed ? 0 : 1;
}
