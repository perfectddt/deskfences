#include "fence_icons.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <span>

namespace icons {
namespace {
constexpr std::size_t maxCache = 128;
constexpr unsigned maxWorkers = 4;
constexpr ULONGLONG warmMilliseconds = 3000;
std::atomic<unsigned> running = 0;

struct DeleteBitmap {
    void operator()(HBITMAP object) const { DeleteObject(object); }
};
using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, DeleteBitmap>;

struct DeleteContext {
    void operator()(HDC dc) const { DeleteDC(dc); }
};
using Context = std::unique_ptr<std::remove_pointer_t<HDC>, DeleteContext>;

Icon TintIcon(HICON icon, int size, COLORREF tint) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const Bitmap color(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    const Context dc(CreateCompatibleDC(nullptr));
    if (!color || !bits || !dc) return {};
    auto pixels = std::span(static_cast<std::uint32_t*>(bits), static_cast<std::size_t>(size) * size);
    std::fill(pixels.begin(), pixels.end(), 0);
    const auto previous = SelectObject(dc.get(), color.get());
    if (!previous || previous == HGDI_ERROR) return {};
    const bool drawn = DrawIconEx(dc.get(), 0, 0, icon, size, size, 0, nullptr, DI_NORMAL) != FALSE;
    GdiFlush();
    SelectObject(dc.get(), previous);
    if (!drawn) return {};

    void* maskBits = nullptr;
    Bitmap legacyMask;
    if (std::none_of(pixels.begin(), pixels.end(), [](auto pixel) { return (pixel >> 24) != 0; })) {
        legacyMask.reset(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &maskBits, nullptr, 0));
        if (!legacyMask || !maskBits) return {};
        const auto old = SelectObject(dc.get(), legacyMask.get());
        if (!old || old == HGDI_ERROR) return {};
        const bool maskDrawn = DrawIconEx(dc.get(), 0, 0, icon, size, size, 0, nullptr, DI_MASK) != FALSE;
        GdiFlush();
        SelectObject(dc.get(), old);
        if (!maskDrawn) return {};
    }

    const auto maskStride = static_cast<std::size_t>((size + 15) / 16) * 2;
    std::vector<BYTE> andMask(maskStride * size, 0);
    for (std::size_t index = 0; index < pixels.size(); ++index) {
        const auto source = pixels[index];
        const unsigned alpha = maskBits
            ? ((static_cast<const std::uint32_t*>(maskBits)[index] & 0xffffff) ? 0 : 255)
            : source >> 24;
        if (alpha == 0) {
            pixels[index] = 0;
            const auto row = index / size;
            const auto column = index % size;
            andMask[(size - row - 1) * maskStride + column / 8] |= static_cast<BYTE>(0x80 >> (column % 8));
            continue;
        }
        const unsigned luminance = (54 * ((source >> 16) & 255) +
            183 * ((source >> 8) & 255) + 19 * (source & 255)) / 256;
        const unsigned shade = 90 + 165 * std::min(luminance, alpha) / alpha;
        const auto channel = [shade, alpha](unsigned value) { return value * shade * alpha / (255 * 255); };
        pixels[index] = (alpha << 24) | (channel(GetRValue(tint)) << 16) |
                        (channel(GetGValue(tint)) << 8) | channel(GetBValue(tint));
    }
    const Bitmap mask(CreateBitmap(size, size, 1, 1, andMask.data()));
    if (!mask) return {};
    ICONINFO result{};
    result.fIcon = TRUE;
    result.hbmColor = color.get();
    result.hbmMask = mask.get();
    return Icon(CreateIconIndirect(&result));
}
}

Icon Load(const Request& request) {
    if (request.pixels < 8 || request.pixels > 128) return {};
    IShellItemImageFactory* factory = nullptr;
    Icon precise;
    bool thumbnail = false;
    const auto adopt = [&](HBITMAP bitmap) {
        const Bitmap color(bitmap);
        if (!color) return;
        BITMAP dimensions{};
        if (!GetObjectW(color.get(), sizeof(dimensions), &dimensions) || dimensions.bmWidth <= 0 || dimensions.bmHeight <= 0) return;
        const auto stride = ((dimensions.bmWidth + 15) / 16) * 2;
        std::vector<BYTE> bits(static_cast<std::size_t>(stride) * dimensions.bmHeight, 0);
        const Bitmap mask(CreateBitmap(dimensions.bmWidth, dimensions.bmHeight, 1, 1, bits.data()));
        ICONINFO info{};
        info.fIcon = TRUE;
        info.hbmColor = color.get();
        info.hbmMask = mask.get();
        if (mask) precise.reset(CreateIconIndirect(&info));
    };
    if (SUCCEEDED(SHCreateItemFromParsingName(request.path.c_str(), nullptr, IID_PPV_ARGS(&factory)))) {
        HBITMAP bitmap = nullptr;
        if (request.thumbnail) {
            const auto result = factory->GetImage({request.pixels, request.pixels},
                static_cast<SIIGBF>(SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK), &bitmap);
            if (SUCCEEDED(result)) adopt(bitmap);
            else if (bitmap) DeleteObject(bitmap);
            thumbnail = static_cast<bool>(precise);
        }
        if (!precise) {
            bitmap = nullptr;
            const auto result = factory->GetImage({request.pixels, request.pixels}, SIIGBF_ICONONLY, &bitmap);
            if (SUCCEEDED(result)) adopt(bitmap);
            else if (bitmap) DeleteObject(bitmap);
            thumbnail = false;
        }
        factory->Release();
    }
    if (precise) {
        // A real thumbnail keeps its own colors. Tinting is only for the shell icon.
        if (!thumbnail && request.tint != layout::systemFenceColor) {
            if (auto tinted = TintIcon(precise.get(), request.pixels, request.tint)) return tinted;
        }
        return precise;
    }
    SHFILEINFOW info{};
    const UINT flags = SHGFI_ICON | (request.pixels <= 16 ? SHGFI_SMALLICON : SHGFI_LARGEICON);
    const bool shellItem = request.path.starts_with(L"::{");
    if (shellItem || request.path.size() >= MAX_PATH) {
        PIDLIST_ABSOLUTE item = nullptr;
        if (SUCCEEDED(SHParseDisplayName(request.path.c_str(), nullptr, &item, 0, nullptr))) {
            SHGetFileInfoW(reinterpret_cast<LPCWSTR>(item), 0, &info, sizeof(info), flags | SHGFI_PIDL);
            CoTaskMemFree(item);
        }
    } else {
        SHGetFileInfoW(request.path.c_str(), 0, &info, sizeof(info), flags);
    }
    if (!info.hIcon) {
        const auto attributes = request.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        const auto ref = request.path.size() < MAX_PATH && !shellItem ? request.path.c_str() : L"item";
        SHGetFileInfoW(ref, attributes, &info, sizeof(info), flags | SHGFI_USEFILEATTRIBUTES);
    }
    Icon original(info.hIcon);
    if (original && request.tint != layout::systemFenceColor) {
        if (auto colored = TintIcon(original.get(), request.pixels, request.tint)) return colored;
    }
    return original;
}

void CALLBACK Cache::Run(PTP_CALLBACK_INSTANCE, void* context) {
    std::unique_ptr<std::shared_ptr<Job>> owner(static_cast<std::shared_ptr<Job>*>(context));
    auto& job = **owner;
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE) {
        try { job.icon = Load(job.request); } catch (...) {}
    }
    if (SUCCEEDED(apartment)) CoUninitialize();
    --running;
    job.ready.store(true, std::memory_order_release);
    if (job.readyEvent) SetEvent(job.readyEvent);
    if (job.notify) PostMessageW(job.notify, job.message, 0, 0);
}

bool Cache::Start(const std::shared_ptr<Job>& job) {
    if (job->started.exchange(true)) return true;
    auto owner = std::make_unique<std::shared_ptr<Job>>(job);
    auto* context = owner.release();
    ++running;
    if (!TrySubmitThreadpoolCallback(Run, context, nullptr)) {
        --running;
        job->started.store(false);
        delete context;
        return false;
    }
    return true;
}

HICON Cache::Get(Request request, HWND notify, UINT message) {
    const auto now = GetTickCount64();
    for (auto& entry : entries_) {
        if (entry.job->request == request) {
            entry.lastUse = now;
            if (!entry.job->started.load()) Start(entry.job);
            return entry.job->ready.load(std::memory_order_acquire) ? entry.job->icon.get() : nullptr;
        }
    }
    if (entries_.size() == maxCache) {
        const auto oldest = std::min_element(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) {
            return a.lastUse < b.lastUse;
        });
        if (now - oldest->lastUse < warmMilliseconds || !oldest->job->ready.load(std::memory_order_acquire)) {
            return nullptr;
        }
        entries_.erase(oldest);
    }

    auto job = std::make_shared<Job>();
    job->request = std::move(request);
    job->notify = notify;
    job->message = message;
    entries_.push_back({job, now});
    if (running.load() < maxWorkers) Start(job);
    return nullptr;
}

HICON Cache::GetBlocking(Request request) {
    const auto now = GetTickCount64();
    std::shared_ptr<Job> job;
    for (auto& entry : entries_) {
        if (entry.job->request == request) {
            entry.lastUse = now;
            job = entry.job;
            break;
        }
    }
    if (!job) {
        if (entries_.size() == maxCache) {
            const auto oldest = std::min_element(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) {
                return a.lastUse < b.lastUse;
            });
            if (!oldest->job->ready.load(std::memory_order_acquire)) {
                if (!Start(oldest->job)) {
                    try { oldest->job->icon = Load(oldest->job->request); } catch (...) {}
                    oldest->job->ready.store(true, std::memory_order_release);
                    if (oldest->job->readyEvent) SetEvent(oldest->job->readyEvent);
                }
                if (oldest->job->readyEvent) WaitForSingleObject(oldest->job->readyEvent, INFINITE);
            }
            entries_.erase(oldest);
        }
        job = std::make_shared<Job>();
        job->request = std::move(request);
        entries_.push_back({job, now});
    }
    if (!job->ready.load(std::memory_order_acquire)) {
        if (!job->started.load() && !Start(job)) {
            try { job->icon = Load(job->request); } catch (...) {}
            job->ready.store(true, std::memory_order_release);
            if (job->readyEvent) SetEvent(job->readyEvent);
        }
        if (job->readyEvent) WaitForSingleObject(job->readyEvent, INFINITE);
    }
    return job->icon.get();
}

void Cache::Pump() {
    for (auto& entry : entries_) {
        if (running.load() >= maxWorkers) return;
        if (!entry.job->started.load()) Start(entry.job);
    }
}

void Cache::Clear() {
    entries_.clear();
}
}
