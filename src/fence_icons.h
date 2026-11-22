#pragma once

#include "layout.h"

#include <atomic>
#include <memory>
#include <vector>

namespace icons {
struct Request {
    std::wstring path;
    int pixels;
    COLORREF tint;
    bool directory;

    bool operator==(const Request&) const = default;
};

struct Destroy {
    void operator()(HICON icon) const { DestroyIcon(icon); }
};
using Icon = std::unique_ptr<std::remove_pointer_t<HICON>, Destroy>;

Icon Load(const Request& request);

class Cache {
public:
    HICON Get(Request request, HWND notify, UINT message);
    void Clear();

private:
    struct Job {
        Request request;
        HWND notify;
        UINT message;
        Icon icon;
        std::atomic<bool> ready = false;
    };
    struct Entry {
        std::shared_ptr<Job> job;
        ULONGLONG lastUse;
    };
    static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context);
    std::vector<Entry> entries_;
};
}
