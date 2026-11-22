#pragma once

#include <windows.h>

#include "desktop_rule.h"

#include <optional>
#include <string>
#include <vector>
#include <filesystem>

namespace desktop {
struct PickerResult {
    std::vector<std::wstring> references;
    std::optional<RuleText> rule;
    std::size_t destination = 0;
    bool reference = true;
};

PickerResult ChooseReferences(HINSTANCE instance, HWND owner, const RuleText& rule,
    const std::filesystem::path& layoutFile = {}, const std::vector<std::wstring>& destinations = {}, std::size_t selected = 0);
bool OpenReference(HWND owner, const std::wstring& path);
}
