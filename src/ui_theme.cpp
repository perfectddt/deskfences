#include "ui_theme.h"
#include "storage.h"

namespace themes {
namespace {
Config& State() { static Config current; return current; }
std::filesystem::path File(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path()/(layoutFile.stem().native()+L"-ui-theme.bin");
}
constexpr DWORD signature=0x31545544;
bool Valid(const Config& config) {
    if (config.preset > Preset::Custom) return false;
    for (const auto& slot : slots) if (config.colors.*slot.member > 0xFFFFFF) return false;
    return true;
}
unsigned Brightness(COLORREF color) { return GetRValue(color)*299+GetGValue(color)*587+GetBValue(color)*114; }
}
const Config& Current() { return State(); }
const Palette& Colors() { return State().colors; }
Palette PresetColors(Preset preset) {
    if (preset == Preset::Light) return {
        RGB(244,247,251),RGB(232,238,246),RGB(255,255,255),RGB(255,255,255),RGB(240,244,249),
        RGB(207,216,229),RGB(28,40,57),RGB(96,113,136),RGB(0,116,190),RGB(213,233,249)};
    if (preset == Preset::Graphite) return {
        RGB(25,27,31),RGB(17,19,23),RGB(20,22,26),RGB(35,38,44),RGB(45,49,56),
        RGB(65,71,81),RGB(236,239,245),RGB(163,172,188),RGB(148,173,255),RGB(46,53,76)};
    return {};
}
COLORREF AccentText() { return Brightness(Colors().accent) >= 140000 ? RGB(16,27,52) : RGB(255,255,255); }
bool Dark() { return Brightness(Colors().canvas) < 140000; }
Config Read(const std::filesystem::path& layoutFile) {
    if (layoutFile.empty()) return {};
    std::ifstream input(File(layoutFile),std::ios::binary);
    DWORD header=0;
    Config config;
    if (!input.read(reinterpret_cast<char*>(&header),sizeof(header)) || header != signature ||
        !input.read(reinterpret_cast<char*>(&config.preset),sizeof(config.preset))) return {};
    for (const auto& slot : slots)
        if (!input.read(reinterpret_cast<char*>(&(config.colors.*slot.member)),sizeof(COLORREF))) return {};
    return Valid(config) && input.peek() == std::char_traits<char>::eof() ? config : Config{};
}
void Load(const std::filesystem::path& layoutFile) { State()=Read(layoutFile); }
bool Save(const std::filesystem::path& layoutFile,const Config& config) {
    if (layoutFile.empty() || !Valid(config)) return false;
    if (!storage::WriteAtomically(File(layoutFile),[&](std::ostream& output) {
        output.write(reinterpret_cast<const char*>(&signature),sizeof(signature));
        output.write(reinterpret_cast<const char*>(&config.preset),sizeof(config.preset));
        for (const auto& slot : slots) output.write(reinterpret_cast<const char*>(&(config.colors.*slot.member)),sizeof(COLORREF));
    })) return false;
    State()=config;
    return true;
}
}
