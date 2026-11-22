#pragma once

#include <windows.h>

#include <filesystem>
#include <string>

namespace peek {
struct Shortcut {
    UINT modifiers = MOD_CONTROL | MOD_ALT;
    UINT key = VK_SPACE;

    bool operator==(const Shortcut&) const = default;
};

enum class ApplyResult { Saved, Invalid, Unavailable, WriteFailed };

class Binding {
public:
    Binding() = default;
    Binding(const Binding&) = delete;
    Binding& operator=(const Binding&) = delete;
    ~Binding();

    void Start(const std::filesystem::path& layoutFile);
    ApplyResult Apply(Shortcut choice, const std::filesystem::path& layoutFile);
    bool Registered() const { return id_ != 0; }
    Shortcut Current() const { return shortcut_; }
    bool Matches(const MSG& message) const;

private:
    int id_ = 0;
    Shortcut shortcut_;
};

std::wstring MenuLabel(const Binding& binding);
bool EditShortcut(HINSTANCE instance, HWND owner, Binding& binding, const std::filesystem::path& layoutFile);
}
