#include "portal.h"

#include <shobjidl.h>

#include <algorithm>

namespace portal {
namespace {
constexpr std::size_t maxVisibleItems = 1000;
constexpr unsigned maxWorkers = 4;
std::atomic<unsigned> running = 0;

void CALLBACK NotifyWindow(PTP_CALLBACK_INSTANCE, void* context, PTP_WAIT, TP_WAIT_RESULT) {
    const auto& subscription = *static_cast<Subscription*>(context);
    PostMessageW(subscription.window, subscription.message, subscription.token, 0);
}

void CALLBACK ReadInBackground(PTP_CALLBACK_INSTANCE, void* context) {
    std::unique_ptr<std::shared_ptr<Job>> holder(static_cast<std::shared_ptr<Job>*>(context));
    auto& job = **holder;
    try {
        const auto notification = FindFirstChangeNotificationW(
            job.listing.folder.c_str(), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
        if (notification != INVALID_HANDLE_VALUE) {
            job.notification.reset(notification);
        }
        job.listing = ReadFolder(job.listing.folder);
    } catch (...) {
        job.listing.error = std::make_error_code(std::errc::io_error);
    }
    --running;
    job.ready.store(true, std::memory_order_release);
}
}

Subscription::~Subscription() {
    if (wait) {
        SetThreadpoolWait(wait, nullptr, nullptr);
        WaitForThreadpoolWaitCallbacks(wait, TRUE);
        CloseThreadpoolWait(wait);
    }
}

std::unique_ptr<Subscription> Subscribe(Notification notification, HWND window, UINT message, WPARAM token) {
    if (!notification) {
        return {};
    }
    auto subscription = std::make_unique<Subscription>();
    subscription->notification = std::move(notification);
    subscription->window = window;
    subscription->message = message;
    subscription->token = token;
    subscription->wait = CreateThreadpoolWait(NotifyWindow, subscription.get(), nullptr);
    if (!subscription->wait) {
        return {};
    }
    SetThreadpoolWait(subscription->wait, subscription->notification.get(), nullptr);
    return subscription;
}

std::filesystem::path ChooseFolder(HWND owner) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) {
        return {};
    }
    std::filesystem::path folder;
    DWORD options{};
    if (SUCCEEDED(dialog->GetOptions(&options)) &&
        SUCCEEDED(dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST)) &&
        SUCCEEDED(dialog->Show(owner))) {
        IShellItem* selection = nullptr;
        if (SUCCEEDED(dialog->GetResult(&selection))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(selection->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                folder = path;
            }
            CoTaskMemFree(path);
            selection->Release();
        }
    }
    dialog->Release();
    return folder;
}

Listing ReadFolder(const std::filesystem::path& folder) {
    Listing listing{folder, {}, {}};
    std::filesystem::directory_iterator current(folder, listing.error);
    const std::filesystem::directory_iterator end;
    while (!listing.error && current != end) {
        if (listing.entries.size() == maxVisibleItems) {
            listing.limited = true;
            break;
        }
        std::error_code typeError;
        const bool directory = current->is_directory(typeError);
        listing.entries.push_back({current->path().filename().wstring(), directory});
        current.increment(listing.error);
    }
    std::sort(listing.entries.begin(), listing.entries.end(), [](const Entry& left, const Entry& right) {
        if (left.directory != right.directory) {
            return left.directory;
        }
        return CompareStringOrdinal(left.name.c_str(), -1, right.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    return listing;
}

std::shared_ptr<Job> Start(const std::filesystem::path& folder) {
    auto job = std::make_shared<Job>();
    job->listing.folder = folder;
    auto holder = std::make_unique<std::shared_ptr<Job>>(job);
    if (running.fetch_add(1) >= maxWorkers) {
        --running;
        return {};
    }
    // Transfer ownership before submitting because the callback can start immediately.
    auto* context = holder.release();
    if (!TrySubmitThreadpoolCallback(ReadInBackground, context, nullptr)) {
        delete context;
        --running;
        return {};
    }
    return job;
}
}
