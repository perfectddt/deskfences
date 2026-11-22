#include "dialog_style.h"
#include "wallpaper.h"
#include "wallpaper_ids.h"

#include <commctrl.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cwchar>
#include <memory>

namespace wallpaper {
namespace {
constexpr int previewWidth = 480;
constexpr int previewHeight = 320;
constexpr UINT_PTR readTimer = 1;
std::atomic<bool> reading = false;

struct Release {
    void operator()(IUnknown* item) const { item->Release(); }
};
template<class T> using Com = std::unique_ptr<T, Release>;

struct CoFree {
    void operator()(wchar_t* value) const { CoTaskMemFree(value); }
};
using ShellString = std::unique_ptr<wchar_t, CoFree>;

std::uint32_t RgbPixel(COLORREF color) {
    return (static_cast<std::uint32_t>(GetRValue(color)) << 16) |
           (static_cast<std::uint32_t>(GetGValue(color)) << 8) | GetBValue(color);
}

std::optional<Image> CurrentWallpaper(const RECT& monitor) {
    IDesktopWallpaper* raw = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&raw)))) {
        return std::nullopt;
    }
    const Com<IDesktopWallpaper> source(raw);
    UINT count = 0;
    if (FAILED(source->GetMonitorDevicePathCount(&count))) return std::nullopt;
    ShellString device;
    std::int64_t bestArea = 0;
    for (UINT index = 0; index < count; ++index) {
        PWSTR path = nullptr;
        if (FAILED(source->GetMonitorDevicePathAt(index, &path))) continue;
        ShellString candidate(path);
        RECT bounds{}, overlap{};
        if (source->GetMonitorRECT(candidate.get(), &bounds) == S_OK &&
            IntersectRect(&overlap, &monitor, &bounds)) {
            const auto area = static_cast<std::int64_t>(overlap.right - overlap.left) *
                              (overlap.bottom - overlap.top);
            if (area > bestArea) {
                bestArea = area;
                device = std::move(candidate);
            }
        }
    }
    COLORREF background = GetSysColor(COLOR_BACKGROUND);
    source->GetBackgroundColor(&background);
    PWSTR path = nullptr;
    const HRESULT result = source->GetWallpaper(device.get(), &path);
    ShellString imagePath(path);
    if (result != S_OK) return std::nullopt;
    if (!path || !path[0]) return Image{1, 1, {RgbPixel(background)}};
    return Decode(std::filesystem::path(path), background);
}

Image Blur(const Image& image) {
    if (image.width < 1 || image.height < 1) return {};
    const auto scaleToFit = std::min({1.0, 96.0 / image.width, 72.0 / image.height});
    Image blurred{std::max(1, static_cast<int>(image.width * scaleToFit)),
                  std::max(1, static_cast<int>(image.height * scaleToFit)), {}};
    blurred.pixels.resize(static_cast<std::size_t>(blurred.width) * blurred.height);
    const int dx = std::max(1, image.width / 35);
    const int dy = std::max(1, image.height / 35);
    constexpr std::array weights{1, 4, 6, 4, 1};
    constexpr unsigned scale = 16 * 16;
    for (int y = 0; y < blurred.height; ++y) {
        const int sourceY = y * image.height / blurred.height;
        for (int x = 0; x < blurred.width; ++x) {
            const int sourceX = x * image.width / blurred.width;
            unsigned red{}, green{}, blue{};
            for (int row = 0; row < 5; ++row) {
                const auto iy = std::clamp(sourceY + (row - 2) * dy, 0, image.height - 1);
                for (int column = 0; column < 5; ++column) {
                    const auto ix = std::clamp(sourceX + (column - 2) * dx, 0, image.width - 1);
                    const auto color = image.pixels[static_cast<std::size_t>(iy) * image.width + ix];
                    const unsigned weight = weights[row] * weights[column];
                    red += ((color >> 16) & 255) * weight;
                    green += ((color >> 8) & 255) * weight;
                    blue += (color & 255) * weight;
                }
            }
            blurred.pixels[static_cast<std::size_t>(y) * blurred.width + x] =
                ((red / scale) << 16) | ((green / scale) << 8) | (blue / scale);
        }
    }
    return blurred;
}

struct BackdropJob {
    std::shared_ptr<Backdrop> backdrop;
    HWND target;
    UINT message;
};

void CALLBACK ReadBackdrop(PTP_CALLBACK_INSTANCE, void* raw) {
    const std::unique_ptr<BackdropJob> job(static_cast<BackdropJob*>(raw));
    const auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(apartment)) {
        try {
            if (const auto image = CurrentWallpaper(job->backdrop->monitor)) job->backdrop->image = Blur(*image);
        } catch (...) {}
        CoUninitialize();
    }
    job->backdrop->ready.store(true, std::memory_order_release);
    PostMessageW(job->target, job->message, 0, 0);
}

struct Job {
    RECT monitor;
    std::optional<Image> image;
    std::atomic<bool> ready = false;
};

void CALLBACK ReadInBackground(PTP_CALLBACK_INSTANCE, void* raw) {
    std::unique_ptr<std::shared_ptr<Job>> context(static_cast<std::shared_ptr<Job>*>(raw));
    auto& job = **context;
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE) {
        try { job.image = CurrentWallpaper(job.monitor); } catch (...) {}
    }
    if (SUCCEEDED(apartment)) CoUninitialize();
    reading.store(false);
    job.ready.store(true, std::memory_order_release);
}

std::shared_ptr<Job> Start(const RECT& monitor) {
    auto job = std::make_shared<Job>();
    job->monitor = monitor;
    auto context = std::make_unique<std::shared_ptr<Job>>(job);
    if (reading.exchange(true)) return {};
    auto* pointer = context.release();
    if (!TrySubmitThreadpoolCallback(ReadInBackground, pointer, nullptr)) {
        delete pointer;
        reading.store(false);
        return {};
    }
    return job;
}

struct Picker {
    RECT monitor;
    std::shared_ptr<Job> job;
    std::optional<Image> image;
    std::optional<COLORREF> result;
    POINT selected{};
};

void ShowSample(HWND dialog, const Picker& picker) {
    const COLORREF color = picker.image->At(picker.selected);
    std::array<wchar_t, 32> label{};
    std::swprintf(label.data(), label.size(), L"已选颜色 #%02X%02X%02X",
        static_cast<unsigned>(GetRValue(color)), static_cast<unsigned>(GetGValue(color)),
        static_cast<unsigned>(GetBValue(color)));
    SetDlgItemTextW(dialog, IDC_WALLPAPER_STATUS, label.data());
    InvalidateRect(GetDlgItem(dialog, IDC_WALLPAPER_PREVIEW), nullptr, FALSE);
    InvalidateRect(GetDlgItem(dialog, IDC_WALLPAPER_SWATCH), nullptr, FALSE);
}

LRESULT CALLBACK PreviewProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                              UINT_PTR identifier, DWORD_PTR context) {
    auto& picker = *reinterpret_cast<Picker*>(context);
    if (message == WM_GETDLGCODE) return DLGC_WANTARROWS;
    if (picker.image && (message == WM_LBUTTONDOWN || message == WM_KEYDOWN)) {
        const auto& image = *picker.image;
        if (message == WM_LBUTTONDOWN) {
            RECT viewport{};
            GetClientRect(window, &viewport);
            if (const auto point = ImagePoint(FitPreview(viewport, image), image,
                                             {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)})) {
                picker.selected = *point;
                SetFocus(window);
            } else {
                return 0;
            }
        } else {
            const LONG dx = std::max(1, image.width / 60);
            const LONG dy = std::max(1, image.height / 60);
            switch (wParam) {
            case VK_LEFT: picker.selected.x -= dx; break;
            case VK_RIGHT: picker.selected.x += dx; break;
            case VK_UP: picker.selected.y -= dy; break;
            case VK_DOWN: picker.selected.y += dy; break;
            default: return DefSubclassProc(window, message, wParam, lParam);
            }
            picker.selected.x = std::clamp(picker.selected.x, 0L, static_cast<LONG>(image.width - 1));
            picker.selected.y = std::clamp(picker.selected.y, 0L, static_cast<LONG>(image.height - 1));
        }
        ShowSample(GetParent(window), picker);
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, PreviewProc, identifier);
    return DefSubclassProc(window, message, wParam, lParam);
}

void DrawPreview(const DRAWITEMSTRUCT& item, const Picker& picker) {
    FillRect(item.hDC, &item.rcItem, GetSysColorBrush(COLOR_BTNFACE));
    if (!picker.image) return;
    const auto& image = *picker.image;
    if (item.CtlID == IDC_WALLPAPER_SWATCH) {
        const HBRUSH brush = CreateSolidBrush(image.At(picker.selected));
        if (brush) {
            FillRect(item.hDC, &item.rcItem, brush);
            DeleteObject(brush);
        }
        return;
    }
    const RECT preview = FitPreview(item.rcItem, image);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = image.width;
    info.bmiHeader.biHeight = -image.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    const int width = preview.right - preview.left;
    const int height = preview.bottom - preview.top;
    StretchDIBits(item.hDC, preview.left, preview.top, width, height,
                  0, 0, image.width, image.height, image.pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    const LONG x = std::clamp(preview.left + MulDiv(picker.selected.x * 2 + 1, width, image.width * 2),
                              preview.left, preview.right - 1);
    const LONG y = std::clamp(preview.top + MulDiv(picker.selected.y * 2 + 1, height, image.height * 2),
                              preview.top, preview.bottom - 1);
    const RECT horizontal{x - 5, y, x + 6, y + 1};
    const RECT vertical{x, y - 5, x + 1, y + 6};
    InvertRect(item.hDC, &horizontal);
    InvertRect(item.hDC, &vertical);
}

INT_PTR CALLBACK PickerProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* picker = reinterpret_cast<Picker*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(picker));
        SetWindowSubclass(GetDlgItem(dialog, IDC_WALLPAPER_PREVIEW), PreviewProc, 1,
                          reinterpret_cast<DWORD_PTR>(picker));
        EnableWindow(GetDlgItem(dialog, IDOK), FALSE);
        picker->job = Start(picker->monitor);
        if (!picker->job || !SetTimer(dialog, readTimer, 100, nullptr)) {
            SetDlgItemTextW(dialog, IDC_WALLPAPER_STATUS, L"壁纸正在读取或暂时不可用，请稍后重试。");
        }
        return TRUE;
    }
    auto* picker = reinterpret_cast<Picker*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!picker) return FALSE;
    if (message == WM_TIMER && wParam == readTimer && picker->job &&
        picker->job->ready.load(std::memory_order_acquire)) {
        KillTimer(dialog, readTimer);
        picker->image = std::move(picker->job->image);
        picker->job.reset();
        if (picker->image) {
            picker->selected = {picker->image->width / 2, picker->image->height / 2};
            ShowSample(dialog, *picker);
            EnableWindow(GetDlgItem(dialog, IDOK), TRUE);
        } else {
            SetDlgItemTextW(dialog, IDC_WALLPAPER_STATUS, L"无法读取此屏的壁纸，仍可使用系统颜色选择器。");
        }
        return TRUE;
    }
    if (message == WM_DRAWITEM) {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item && (item->CtlID == IDC_WALLPAPER_PREVIEW || item->CtlID == IDC_WALLPAPER_SWATCH)) {
            DrawPreview(*item, *picker);
            return TRUE;
        }
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDOK && picker->image) {
        picker->result = picker->image->At(picker->selected);
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    return FALSE;
}
}

COLORREF Image::At(POINT pixel) const {
    const auto color = pixels[static_cast<std::size_t>(pixel.y) * width + pixel.x];
    return RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
}

std::optional<Image> Decode(const std::filesystem::path& file, COLORREF background, int maxWidth, int maxHeight) {
    IWICImagingFactory* factoryRaw = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factoryRaw)))) return std::nullopt;
    const Com<IWICImagingFactory> factory(factoryRaw);
    IWICBitmapDecoder* decoderRaw = nullptr;
    if (FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
               WICDecodeMetadataCacheOnDemand, &decoderRaw))) return std::nullopt;
    const Com<IWICBitmapDecoder> decoder(decoderRaw);
    IWICBitmapFrameDecode* frameRaw = nullptr;
    if (FAILED(decoder->GetFrame(0, &frameRaw))) return std::nullopt;
    const Com<IWICBitmapFrameDecode> frame(frameRaw);
    UINT width = 0, height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height) return std::nullopt;
    constexpr std::uint64_t maxSourcePixels = 64ull * 1024 * 1024;
    if (static_cast<std::uint64_t>(width) * height > maxSourcePixels) return std::nullopt;
    const double ratio = std::min({1.0, static_cast<double>(maxWidth) / width,
                                   static_cast<double>(maxHeight) / height});
    Image image{std::max(1, static_cast<int>(width * ratio)),
                std::max(1, static_cast<int>(height * ratio)), {}};
    IWICBitmapScaler* scalerRaw = nullptr;
    if (FAILED(factory->CreateBitmapScaler(&scalerRaw))) return std::nullopt;
    const Com<IWICBitmapScaler> scaler(scalerRaw);
    if (FAILED(scaler->Initialize(frame.get(), image.width, image.height, WICBitmapInterpolationModeFant))) {
        return std::nullopt;
    }
    IWICFormatConverter* converterRaw = nullptr;
    if (FAILED(factory->CreateFormatConverter(&converterRaw))) return std::nullopt;
    const Com<IWICFormatConverter> converter(converterRaw);
    if (FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeCustom))) return std::nullopt;
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height);
    if (FAILED(converter->CopyPixels(nullptr, image.width * sizeof(std::uint32_t),
                                    static_cast<UINT>(image.pixels.size() * sizeof(std::uint32_t)),
                                    reinterpret_cast<BYTE*>(image.pixels.data())))) return std::nullopt;
    for (auto& pixel : image.pixels) {
        const auto alpha = pixel >> 24;
        if (alpha != 255) {
            const auto blend = [alpha](unsigned value, unsigned base) {
                return (value * alpha + base * (255 - alpha) + 127) / 255;
            };
            pixel = (blend((pixel >> 16) & 255, GetRValue(background)) << 16) |
                    (blend((pixel >> 8) & 255, GetGValue(background)) << 8) |
                    blend(pixel & 255, GetBValue(background));
        }
    }
    return image;
}

RECT FitPreview(const RECT& viewport, const Image& image) {
    const LONG width = std::max(1L, viewport.right - viewport.left);
    const LONG height = std::max(1L, viewport.bottom - viewport.top);
    const bool wide = static_cast<std::int64_t>(width) * image.height <=
                      static_cast<std::int64_t>(height) * image.width;
    const LONG scaledWidth = wide ? width : std::max(1, MulDiv(height, image.width, image.height));
    const LONG scaledHeight = wide ? std::max(1, MulDiv(width, image.height, image.width)) : height;
    const LONG x = viewport.left + (width - scaledWidth) / 2;
    const LONG y = viewport.top + (height - scaledHeight) / 2;
    return {x, y, x + scaledWidth, y + scaledHeight};
}

std::optional<POINT> ImagePoint(const RECT& preview, const Image& image, POINT point) {
    if (!PtInRect(&preview, point)) return std::nullopt;
    return POINT{
        static_cast<LONG>(static_cast<std::int64_t>(point.x - preview.left) * image.width /
                          (preview.right - preview.left)),
        static_cast<LONG>(static_cast<std::int64_t>(point.y - preview.top) * image.height /
                          (preview.bottom - preview.top)),
    };
}

std::shared_ptr<Backdrop> StartBackdrop(const RECT& monitor, HWND target, UINT message) {
    auto backdrop = std::make_shared<Backdrop>();
    backdrop->monitor = monitor;
    auto job = std::make_unique<BackdropJob>(BackdropJob{backdrop, target, message});
    if (!TrySubmitThreadpoolCallback(ReadBackdrop, job.get(), nullptr)) return {};
    job.release();
    return backdrop;
}

std::optional<COLORREF> Pick(HINSTANCE instance, HWND owner, const RECT& monitor) {
    Picker picker{monitor, {}, {}, {}, {}};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_WALLPAPER_PICKER), owner, PickerProc,
                    reinterpret_cast<LPARAM>(&picker));
    return picker.result;
}
}
