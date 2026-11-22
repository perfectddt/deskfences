#pragma once

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>
#include <atomic>
#include <memory>

namespace wallpaper {
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;

    COLORREF At(POINT pixel) const;
};

struct Backdrop {
    RECT monitor;
    Image image;
    std::atomic<bool> ready = false;
};

std::shared_ptr<Backdrop> StartBackdrop(const RECT& monitor, HWND target, UINT message);

std::optional<Image> Decode(const std::filesystem::path& file, COLORREF background, int maxWidth = 480, int maxHeight = 320);
RECT FitPreview(const RECT& viewport, const Image& image);
std::optional<POINT> ImagePoint(const RECT& preview, const Image& image, POINT point);
std::optional<COLORREF> Pick(HINSTANCE instance, HWND owner, const RECT& monitor);
}
