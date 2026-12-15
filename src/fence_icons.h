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
    // A picture's own thumbnail. Off is the shell icon, and the two do not share a cache entry.
    bool thumbnail = false;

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
    HICON GetBlocking(Request request);
    void Pump();
    void Clear();

private:
    struct Job {
        Request request;
        HWND notify;
        UINT message;
        Icon icon;
        HANDLE readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::atomic<bool> ready = false;
        std::atomic<bool> started = false;

        ~Job() { if (readyEvent) CloseHandle(readyEvent); }
    };
    struct Entry {
        std::shared_ptr<Job> job;
        ULONGLONG lastUse;
    };
    static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context);
    bool Start(const std::shared_ptr<Job>& job);
    std::vector<Entry> entries_;
};
}
