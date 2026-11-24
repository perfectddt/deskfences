#include "desktop_catalog.h"

#include <shlobj.h>

#include <algorithm>
#include <filesystem>

namespace desktop {
namespace {
constexpr std::size_t maxItems = 4096;
constexpr unsigned maxWorkers = 2;
std::atomic<unsigned> running = 0;

struct CoRelease {
    void operator()(IUnknown* value) const { value->Release(); }
};

struct CoFree {
    void operator()(void* value) const { CoTaskMemFree(value); }
};

std::wstring ShellName(PCIDLIST_ABSOLUTE id, SIGDN kind) {
    PWSTR value = nullptr;
    const HRESULT result = SHGetNameFromIDList(id, kind, &value);
    std::unique_ptr<wchar_t, CoFree> owned(value);
    return SUCCEEDED(result) && value ? std::wstring(value) : std::wstring();
}

std::filesystem::path KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR value = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &value)) && value) {
        path = std::filesystem::path(value).lexically_normal();
    }
    CoTaskMemFree(value);
    return path;
}

// Explorer's desktop namespace also exposes profile, cloud, and virtual folders.
// Only direct children of the real desktop directories appear as desktop icons.
bool OnDesktop(const std::filesystem::path& item, const std::filesystem::path& desktop,
               const std::filesystem::path& shared) {
    if (!item.is_absolute()) return false;
    const auto parent = item.lexically_normal().parent_path().native();
    const auto matches = [&](const std::filesystem::path& folder) {
        return !folder.empty() &&
            CompareStringOrdinal(parent.c_str(), -1, folder.c_str(), -1, TRUE) == CSTR_EQUAL;
    };
    return matches(desktop) || matches(shared);
}

void ReadCatalog(Catalog& catalog) {
    IShellFolder* folder = nullptr;
    catalog.result = SHGetDesktopFolder(&folder);
    if (FAILED(catalog.result)) {
        return;
    }
    std::unique_ptr<IShellFolder, CoRelease> desktop(folder);
    IEnumIDList* enumerator = nullptr;
    catalog.result = desktop->EnumObjects(nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &enumerator);
    if (FAILED(catalog.result) || !enumerator) {
        return;
    }
    std::unique_ptr<IEnumIDList, CoRelease> list(enumerator);
    const auto userDesktop = KnownFolder(FOLDERID_Desktop);
    const auto publicDesktop = KnownFolder(FOLDERID_PublicDesktop);
    for (std::size_t scanned = 0; ; ++scanned) {
        PITEMID_CHILD child = nullptr;
        catalog.result = list->Next(1, &child, nullptr);
        std::unique_ptr<ITEMIDLIST, CoFree> id(child);
        if (catalog.result != S_OK || !child) {
            break;
        }
        if (scanned == maxItems) {
            catalog.limited = true;
            break;
        }
        auto reference = ShellName(child, SIGDN_FILESYSPATH);
        bool file = false;
        if (!reference.empty()) {
            SFGAOF attributes = SFGAO_FOLDER | SFGAO_LINK;
            PCUITEMID_CHILD item = child;
            if (SUCCEEDED(desktop->GetAttributesOf(1, &item, &attributes))) {
                file = !(attributes & SFGAO_FOLDER) || (attributes & SFGAO_LINK);
            }
        }
        if (reference.empty() || !OnDesktop(reference, userDesktop, publicDesktop)) {
            continue;
        }
        auto name = ShellName(child, SIGDN_NORMALDISPLAY);
        catalog.items.push_back({name.empty() ? reference : std::move(name),
                                 std::move(reference), file});
    }
    std::sort(catalog.items.begin(), catalog.items.end(), [](const Item& left, const Item& right) {
        return CompareStringOrdinal(left.name.c_str(), -1, right.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
}

void CALLBACK ReadInBackground(PTP_CALLBACK_INSTANCE, void* raw) {
    std::unique_ptr<std::shared_ptr<Catalog>> context(static_cast<std::shared_ptr<Catalog>*>(raw));
    auto& catalog = **context;
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    try {
        if (SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE) {
            ReadCatalog(catalog);
        } else {
            catalog.result = apartment;
        }
    } catch (...) {
        catalog.result = E_FAIL;
    }
    if (SUCCEEDED(apartment)) {
        CoUninitialize();
    }
    --running;
    catalog.ready.store(true, std::memory_order_release);
}

}

std::shared_ptr<Catalog> StartCatalog() {
    auto catalog = std::make_shared<Catalog>();
    auto context = std::make_unique<std::shared_ptr<Catalog>>(catalog);
    if (running.fetch_add(1) >= maxWorkers) {
        --running;
        return {};
    }
    auto* parameter = context.release();
    if (!TrySubmitThreadpoolCallback(ReadInBackground, parameter, nullptr)) {
        delete parameter;
        --running;
        return {};
    }
    return catalog;
}
}

