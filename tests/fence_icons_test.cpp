#include "fence_icons.h"

#include <objbase.h>

#include <algorithm>
#include <array>
#include <iostream>

int main() {
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(apartment)) return 1;
    const auto report = [](bool condition, const char* message) {
        if (!condition) std::cerr << message << '\n';
        return condition;
    };
    std::array<wchar_t, MAX_PATH> system{};
    const auto length = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
    if (length == 0 || length >= system.size()) {
        CoUninitialize();
        return 1;
    }
    const std::wstring file = std::wstring(system.data(), length) + L"\\kernel32.dll";
    const auto original = icons::Load({file, 16, layout::systemFenceColor, false});
    const auto tinted = icons::Load({file, 32, RGB(220, 0, 0), false});
    const auto missing = icons::Load({L"C:\\DeskFences-missing-icon-fixture.txt", 16, layout::systemFenceColor, false});
    bool passed = report(original && tinted && missing, "Could not load Shell icons or missing-file fallback.");
    const auto large = icons::Load({file, 64, layout::systemFenceColor, false});
    ICONINFO highResolution{};
    if (large && GetIconInfo(large.get(), &highResolution)) {
        BITMAP bitmap{};
        passed &= report(highResolution.hbmColor && GetObjectW(highResolution.hbmColor, sizeof(bitmap), &bitmap) &&
            bitmap.bmWidth >= 64 && bitmap.bmHeight >= 64, "Large icon extraction returned a small bitmap.");
        if (highResolution.hbmColor) DeleteObject(highResolution.hbmColor);
        if (highResolution.hbmMask) DeleteObject(highResolution.hbmMask);
    } else passed = false;
    ICONINFO image{};
    if (tinted && GetIconInfo(tinted.get(), &image)) {
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = 32;
        bitmap.bmiHeader.biHeight = -32;
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        std::array<std::uint32_t, 32 * 32> pixels{};
        const HDC dc = CreateCompatibleDC(nullptr);
        const int lines = dc && image.hbmColor
            ? GetDIBits(dc, image.hbmColor, 0, 32, pixels.data(), &bitmap, DIB_RGB_COLORS) : 0;
        passed &= report(lines == 32 &&
            std::any_of(pixels.begin(), pixels.end(), [](auto color) { return (color & 0xFFFF0000) > 0xFF000000; }) &&
            std::none_of(pixels.begin(), pixels.end(), [](auto color) { return (color & 0x0000FFFF) != 0; }),
            "Tint did not produce a red 32-pixel icon with intact alpha.");
        if (dc) DeleteDC(dc);
        if (image.hbmColor) DeleteObject(image.hbmColor);
        if (image.hbmMask) DeleteObject(image.hbmMask);
    } else {
        passed = false;
    }
    CoUninitialize();
    return passed ? 0 : 1;
}
