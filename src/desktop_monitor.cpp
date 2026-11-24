#include "desktop_monitor.h"

#include <shlobj.h>

#include <algorithm>

namespace desktop {
Registrations Watch(HWND window, UINT message) {
    Registrations registrations{};
    const std::array<const KNOWNFOLDERID*, 2> folders{&FOLDERID_Desktop, &FOLDERID_PublicDesktop};
    for (std::size_t index = 0; index < folders.size(); ++index) {
        PWSTR path = nullptr;
        PIDLIST_ABSOLUTE id = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*folders[index], KF_FLAG_DONT_VERIFY, nullptr, &path))) {
            if (SUCCEEDED(SHParseDisplayName(path, nullptr, &id, 0, nullptr))) {
                SHChangeNotifyEntry entry{id, FALSE};
                registrations[index] = SHChangeNotifyRegister(window,
                    SHCNRF_InterruptLevel | SHCNRF_ShellLevel | SHCNRF_NewDelivery,
                    SHCNE_CREATE | SHCNE_DELETE | SHCNE_RENAMEITEM | SHCNE_UPDATEITEM | SHCNE_UPDATEDIR,
                    message, 1, &entry);
            }
            CoTaskMemFree(path);
        }
        CoTaskMemFree(id);
    }
    return registrations;
}

void Unwatch(Registrations& registrations) {
    for (auto& registration : registrations) {
        if (registration != 0) {
            SHChangeNotifyDeregister(registration);
            registration = 0;
        }
    }
}

bool AcknowledgeChange(WPARAM handle, LPARAM process, LONG* event) {
    PIDLIST_ABSOLUTE* items = nullptr;
    LONG value = 0;
    const HANDLE lock = SHChangeNotification_Lock(reinterpret_cast<HANDLE>(handle),
        static_cast<DWORD>(process), &items, &value);
    if (!lock) {
        return false;
    }
    if (event) *event = value;
    SHChangeNotification_Unlock(lock);
    return true;
}

std::vector<const Item*> DesktopBaseline::FindNewFiles(const Catalog& catalog) {
    const auto less = [](const std::wstring& left, const std::wstring& right) {
        return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    };
    std::vector<std::wstring> present;
    std::vector<const Item*> added;
    for (const auto& item : catalog.items) {
        if (!item.file && item.reference.starts_with(L"::{")) {
            continue;
        }
        present.push_back(item.reference);
        if (initialized_ && !std::binary_search(previous_.begin(), previous_.end(), item.reference, less)) {
            added.push_back(&item);
        }
    }
    std::sort(present.begin(), present.end(), less);
    previous_ = std::move(present);
    initialized_ = true;
    return added;
}
}
