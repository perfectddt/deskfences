#pragma once
#include <windows.h>
#include <array>
#include <filesystem>

namespace themes {
enum class Preset : DWORD { DeskBox, Light, Graphite, Custom };
struct Palette {
    COLORREF canvas=RGB(16,23,34);
    COLORREF sidebar=RGB(3,12,33);
    COLORREF topbar=RGB(4,14,29);
    COLORREF card=RGB(30,38,51);
    COLORREF field=RGB(40,49,63);
    COLORREF edge=RGB(49,61,77);
    COLORREF ink=RGB(233,239,250);
    COLORREF muted=RGB(154,172,201);
    COLORREF accent=RGB(58,194,240);
    COLORREF selection=RGB(21,33,58);
};
struct Config { Preset preset=Preset::DeskBox; Palette colors; };
struct Slot { const wchar_t* name; COLORREF Palette::*member; };
inline constexpr std::array slots{
    Slot{L"页面背景",&Palette::canvas},Slot{L"左侧目录",&Palette::sidebar},
    Slot{L"顶部栏",&Palette::topbar},Slot{L"设置卡片",&Palette::card},
    Slot{L"输入框",&Palette::field},Slot{L"边框与分隔线",&Palette::edge},
    Slot{L"主要文字",&Palette::ink},Slot{L"次要文字",&Palette::muted},
    Slot{L"强调色与按钮",&Palette::accent},Slot{L"目录选中背景",&Palette::selection}};
const Config& Current();
const Palette& Colors();
Palette PresetColors(Preset preset);
COLORREF AccentText();
bool Dark();
Config Read(const std::filesystem::path& layoutFile);
void Load(const std::filesystem::path& layoutFile);
bool Save(const std::filesystem::path& layoutFile,const Config& config);
void Edit(HINSTANCE instance,HWND owner,const std::filesystem::path& layoutFile);
}
