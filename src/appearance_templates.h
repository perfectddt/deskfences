#pragma once
#include "layout.h"
#include <functional>
namespace presets {
struct Template { std::wstring name; layout::Appearance style; std::filesystem::path file; };
std::vector<Template> Load(const std::filesystem::path& layoutFile);
bool Save(const std::filesystem::path& layoutFile,std::wstring name,const layout::Appearance& style);
void Open(HINSTANCE instance,HWND owner,const std::filesystem::path& layoutFile,
    const layout::Appearance& current,const std::function<bool(layout::Appearance)>& apply);
}
