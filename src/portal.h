#pragma once

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <vector>

namespace portal {
struct Entry {
    std::wstring name;
    bool directory;
};

struct Listing {
    std::filesystem::path folder;
    std::vector<Entry> entries;
    std::error_code error;
    bool limited = false;
};

struct CloseNotification {
    void operator()(void* handle) const { FindCloseChangeNotification(handle); }
};
using Notification = std::unique_ptr<void, CloseNotification>;

struct Subscription {
    Notification notification;
    PTP_WAIT wait = nullptr;
    HWND window;
    UINT message;
    WPARAM token;

    ~Subscription();
};

struct Job {
    Listing listing;
    Notification notification;
    std::atomic<bool> ready = false;
};

std::filesystem::path ChooseFolder(HWND owner);
Listing ReadFolder(const std::filesystem::path& folder);
std::shared_ptr<Job> Start(const std::filesystem::path& folder);
std::unique_ptr<Subscription> Subscribe(Notification notification, HWND window, UINT message, WPARAM token);
}
