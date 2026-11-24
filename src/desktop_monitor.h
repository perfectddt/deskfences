#pragma once

#include "desktop_catalog.h"

#include <array>

namespace desktop {
using Registrations = std::array<ULONG, 2>;
Registrations Watch(HWND window, UINT message);
void Unwatch(Registrations& registrations);
bool AcknowledgeChange(WPARAM handle, LPARAM process, LONG* event = nullptr);

class DesktopBaseline {
public:
    std::vector<const Item*> FindNewFiles(const Catalog& catalog);
private:
    std::vector<std::wstring> previous_;
    bool initialized_ = false;
};
}
