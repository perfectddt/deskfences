#pragma once

#include <windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace desktop {
struct Item {
    std::wstring name;
    std::wstring reference;
    bool file;
};

struct Catalog {
    std::vector<Item> items;
    HRESULT result = S_OK;
    bool limited = false;
    std::atomic<bool> ready = false;
};

std::shared_ptr<Catalog> StartCatalog();
}
