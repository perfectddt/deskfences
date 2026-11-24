#include "color_picker.h"
#include "dialog_style.h"
#include "ui_theme.h"
#include "wallpaper.h"

#include <commctrl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>

#ifndef GET_X_LPARAM
#define GET_X_LPARAM(value) (static_cast<int>(static_cast<short>(LOWORD(value))))
#define GET_Y_LPARAM(value) (static_cast<int>(static_cast<short>(HIWORD(value))))
#endif

namespace colorpicker {
namespace {
constexpr int tabBasic = 901, tabCustom = 902, tabAdvanced = 903;
constexpr int pageBasic = 904, pageCustom = 905, pageAdvanced = 906;
constexpr int basicMap = 910, basicGray = 911;
constexpr int hueMap = 920, hueBar = 921, modeBox = 922, modeLabel = 923;
constexpr int wheel = 930;
constexpr int redBox = 940, greenBox = 941, blueBox = 942, hexBox = 943;
constexpr int newSwatch = 950, oldSwatch = 951, eyedrop = 952, wallpaperPick = 953;

struct Session {
    HINSTANCE instance = nullptr;
    COLORREF original = 0;
    COLORREF color = 0;
    RECT monitor{};
    bool syncing = false;
    bool result = false;
    int page = 0;
};

COLORREF Hsv(double hue, double saturation, double value) {
    const double chroma = value * saturation;
    const double section = std::fmod(hue, 360.0) / 60.0;
    const double x = chroma * (1.0 - std::abs(std::fmod(section, 2.0) - 1.0));
    const double match = value - chroma;
    double red = 0, green = 0, blue = 0;
    const int band = static_cast<int>(section);
    if (band == 0) { red = chroma; green = x; }
    else if (band == 1) { red = x; green = chroma; }
    else if (band == 2) { green = chroma; blue = x; }
    else if (band == 3) { green = x; blue = chroma; }
    else if (band == 4) { red = x; blue = chroma; }
    else { red = chroma; blue = x; }
    const auto channel = [match](double part) {
        return static_cast<BYTE>(std::clamp((part + match) * 255.0 + 0.5, 0.0, 255.0));
    };
    return RGB(channel(red), channel(green), channel(blue));
}

void HsvOf(COLORREF color, double& hue, double& saturation, double& value) {
    const double red = GetRValue(color) / 255.0, green = GetGValue(color) / 255.0, blue = GetBValue(color) / 255.0;
    const double maximum = std::max({red, green, blue}), minimum = std::min({red, green, blue});
    const double delta = maximum - minimum;
    value = maximum;
    saturation = maximum == 0 ? 0 : delta / maximum;
    if (delta == 0) hue = 0;
    else if (maximum == red) hue = std::fmod((green - blue) / delta, 6.0) * 60.0;
    else if (maximum == green) hue = ((blue - red) / delta + 2.0) * 60.0;
    else hue = ((red - green) / delta + 4.0) * 60.0;
    if (hue < 0) hue += 360.0;
}

std::wstring Hex(COLORREF color) {
    std::array<wchar_t, 8> text{};
    std::swprintf(text.data(), text.size(), L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
    return text.data();
}

std::optional<COLORREF> ParseHex(std::wstring_view text) {
    if (!text.empty() && text.front() == L'#') text.remove_prefix(1);
    if (text.size() != 6) return std::nullopt;
    unsigned value = 0;
    for (const wchar_t character : text) {
        value *= 16;
        if (character >= L'0' && character <= L'9') value += character - L'0';
        else if (character >= L'A' && character <= L'F') value += character - L'A' + 10;
        else if (character >= L'a' && character <= L'f') value += character - L'a' + 10;
        else return std::nullopt;
    }
    return RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
}

void ShowPage(HWND dialog, int page) {
    const int pages[]{pageBasic, pageCustom, pageAdvanced};
    const int controls[]{basicMap, basicGray, hueMap, hueBar, modeBox, modeLabel, wheel};
    for (const int id : pages) ShowWindow(GetDlgItem(dialog, id), id == page ? SW_SHOW : SW_HIDE);
    for (const int id : controls) {
        const bool basic = id == basicMap || id == basicGray;
        const bool custom = id == hueMap || id == hueBar || id == modeBox || id == modeLabel;
        const bool visible = (page == pageBasic && basic) || (page == pageCustom && custom) ||
            (page == pageAdvanced && id == wheel);
        ShowWindow(GetDlgItem(dialog, id), visible ? SW_SHOW : SW_HIDE);
    }
    CheckRadioButton(dialog, tabBasic, tabAdvanced,
        page == pageCustom ? tabCustom : page == pageAdvanced ? tabAdvanced : tabBasic);
}

void PaintBlock(HDC dc, const RECT& rect, COLORREF color) {
    SetDCBrushColor(dc, color);
    SetDCPenColor(dc, themes::Colors().edge);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, 8, 8);
}

void Marker(HDC dc, int x, int y) {
    SetDCPenColor(dc, RGB(255, 255, 255));
    SelectObject(dc, GetStockObject(DC_PEN));
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, x - 5, y - 5, x + 6, y + 6);
    SetDCPenColor(dc, RGB(16, 16, 16));
    Ellipse(dc, x - 6, y - 6, x + 7, y + 7);
}

void FillGradient(HDC dc, const RECT& rect, COLORREF left, COLORREF right) {
    TRIVERTEX vertex[]{{
        rect.left, rect.top, static_cast<COLOR16>(GetRValue(left) << 8), static_cast<COLOR16>(GetGValue(left) << 8),
        static_cast<COLOR16>(GetBValue(left) << 8), 0},
        {rect.right, rect.bottom, static_cast<COLOR16>(GetRValue(right) << 8), static_cast<COLOR16>(GetGValue(right) << 8),
        static_cast<COLOR16>(GetBValue(right) << 8), 0}};
    GRADIENT_RECT span{0, 1};
    GradientFill(dc, vertex, 2, &span, 1, GRADIENT_FILL_RECT_H);
}

void PaintMap(const DRAWITEMSTRUCT& item, COLORREF color) {
    const RECT& rect = item.rcItem;
    const int columns = 18, rows = 12;
    const int width = std::max(1L, rect.right - rect.left), height = std::max(1L, rect.bottom - rect.top);
    double hue = 0, saturation = 0, value = 0;
    HsvOf(color, hue, saturation, value);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const COLORREF cell = Hsv(column * 360.0 / columns, 0.55 + 0.45 * (1.0 - row / (rows - 1.0)),
                1.0 - 0.75 * row / (rows - 1.0));
            RECT box{rect.left + column * width / columns, rect.top + row * height / rows,
                rect.left + (column + 1) * width / columns, rect.top + (row + 1) * height / rows};
            SetDCBrushColor(item.hDC, cell);
            FillRect(item.hDC, &box, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }
    const int column = std::clamp(static_cast<int>(hue / 360.0 * columns), 0, columns - 1);
    const int row = std::clamp(static_cast<int>((1.0 - value) * (rows - 1)), 0, rows - 1);
    RECT mark{rect.left + column * width / columns, rect.top + row * height / rows,
        rect.left + (column + 1) * width / columns, rect.top + (row + 1) * height / rows};
    SetDCPenColor(item.hDC, RGB(255, 255, 255));
    SelectObject(item.hDC, GetStockObject(DC_PEN));
    SelectObject(item.hDC, GetStockObject(NULL_BRUSH));
    Rectangle(item.hDC, mark.left, mark.top, mark.right, mark.bottom);
}

COLORREF MapColor(const RECT& rect, POINT point) {
    const int columns = 18, rows = 12;
    const int width = std::max(1L, rect.right - rect.left), height = std::max(1L, rect.bottom - rect.top);
    const int column = std::clamp(static_cast<int>((point.x - rect.left) * columns / width), 0, columns - 1);
    const int row = std::clamp(static_cast<int>((point.y - rect.top) * rows / height), 0, rows - 1);
    return Hsv(column * 360.0 / columns, 0.55 + 0.45 * (1.0 - row / (rows - 1.0)), 1.0 - 0.75 * row / (rows - 1.0));
}

void PaintHueMap(const DRAWITEMSTRUCT& item, COLORREF color) {
    const RECT& rect = item.rcItem;
    double hue = 0, saturation = 0, value = 0;
    HsvOf(color, hue, saturation, value);
    const COLORREF pure = Hsv(hue, 1, 1);
    const int width = std::max(1L, rect.right - rect.left);
    const int height = std::max(1L, rect.bottom - rect.top);
    for (int x = 0; x < width; x += 2) {
        const double mix = x / static_cast<double>(width);
        const COLORREF top = RGB(
            static_cast<BYTE>(GetRValue(pure) + (255 - GetRValue(pure)) * mix),
            static_cast<BYTE>(GetGValue(pure) + (255 - GetGValue(pure)) * mix),
            static_cast<BYTE>(GetBValue(pure) + (255 - GetBValue(pure)) * mix));
        TRIVERTEX vertex[]{{
            rect.left + x, rect.top, static_cast<COLOR16>(GetRValue(top) << 8), static_cast<COLOR16>(GetGValue(top) << 8),
            static_cast<COLOR16>(GetBValue(top) << 8), 0},
            {rect.left + std::min(width, x + 2), rect.top + height, 0, 0, 0, 0}};
        GRADIENT_RECT span{0, 1};
        GradientFill(item.hDC, vertex, 2, &span, 1, GRADIENT_FILL_RECT_V);
    }
    Marker(item.hDC, rect.left + static_cast<int>(saturation * (rect.right - rect.left - 1)),
        rect.top + static_cast<int>((1.0 - value) * (rect.bottom - rect.top - 1)));
}

COLORREF HueMapColor(const RECT& rect, POINT point, COLORREF current) {
    double hue = 0, saturation = 0, value = 0;
    HsvOf(current, hue, saturation, value);
    saturation = std::clamp((point.x - rect.left) / std::max(1.0, static_cast<double>(rect.right - rect.left - 1)), 0.0, 1.0);
    value = 1.0 - std::clamp((point.y - rect.top) / std::max(1.0, static_cast<double>(rect.bottom - rect.top - 1)), 0.0, 1.0);
    return Hsv(hue, saturation, value);
}

void PaintHueBar(const DRAWITEMSTRUCT& item, COLORREF color) {
    const RECT& rect = item.rcItem;
    const int bands = 6;
    const int width = std::max(1L, rect.right - rect.left);
    for (int band = 0; band < bands; ++band) {
        RECT slice{rect.left + band * width / bands, rect.top, rect.left + (band + 1) * width / bands, rect.bottom};
        FillGradient(item.hDC, slice, Hsv(band * 60.0, 1, 1), Hsv((band + 1) * 60.0, 1, 1));
    }
    double hue = 0, saturation = 0, value = 0;
    HsvOf(color, hue, saturation, value);
    const int marker = rect.left + static_cast<int>(hue / 360.0 * (rect.right - rect.left - 1));
    SetDCPenColor(item.hDC, RGB(255, 255, 255));
    SelectObject(item.hDC, GetStockObject(DC_PEN));
    MoveToEx(item.hDC, marker, rect.top, nullptr);
    LineTo(item.hDC, marker, rect.bottom);
}

COLORREF HueBarColor(const RECT& rect, POINT point, COLORREF current) {
    double hue = 0, saturation = 0, value = 0;
    HsvOf(current, hue, saturation, value);
    hue = std::clamp((point.x - rect.left) / std::max(1.0, static_cast<double>(rect.right - rect.left - 1)), 0.0, 1.0) * 360.0;
    if (hue >= 360.0) hue = 359.0;
    return Hsv(hue, std::max(saturation, 0.01), std::max(value, 0.01));
}

void PaintWheel(const DRAWITEMSTRUCT& item, COLORREF color) {
    const RECT& rect = item.rcItem;
    const int width = rect.right - rect.left, height = rect.bottom - rect.top;
    const int size = std::min(width, height);
    const int left = rect.left + (width - size) / 2, top = rect.top + (height - size) / 2;
    const double center = size / 2.0, outer = center - 2, inner = outer * 0.72;
    double hue = 0, saturation = 0, value = 0;
    HsvOf(color, hue, saturation, value);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double dx = x - center, dy = y - center, radius = std::sqrt(dx * dx + dy * dy);
            COLORREF pixel = themes::Colors().card;
            if (radius <= outer && radius >= inner) {
                double angle = std::atan2(dy, dx) * 180.0 / 3.141592653589793;
                if (angle < 0) angle += 360.0;
                pixel = Hsv(angle, 1, 1);
            } else if (radius < inner - 4) {
                const double local = (x - (center - inner * 0.72)) / std::max(1.0, inner * 1.44);
                pixel = Hsv(hue, std::clamp(local, 0.0, 1.0), std::clamp(1.0 - (y - (center - inner * 0.62)) / std::max(1.0, inner * 1.24), 0.0, 1.0));
            }
            SetPixelV(item.hDC, left + x, top + y, pixel);
        }
    }
    const double radians = hue * 3.141592653589793 / 180.0;
    const double ring = (inner + outer) / 2.0;
    Marker(item.hDC, left + static_cast<int>(center + std::cos(radians) * ring),
        top + static_cast<int>(center + std::sin(radians) * ring));
}

std::optional<COLORREF> WheelColor(const RECT& rect, POINT point, COLORREF current) {
    const int width = rect.right - rect.left, height = rect.bottom - rect.top;
    const int size = std::min(width, height);
    const int left = rect.left + (width - size) / 2, top = rect.top + (height - size) / 2;
    const double center = size / 2.0, outer = center - 2, inner = outer * 0.72;
    const double dx = point.x - left - center, dy = point.y - top - center, radius = std::sqrt(dx * dx + dy * dy);
    double hue = 0, saturation = 0, value = 0;
    HsvOf(current, hue, saturation, value);
    if (radius <= outer && radius >= inner) {
        hue = std::atan2(dy, dx) * 180.0 / 3.141592653589793;
        if (hue < 0) hue += 360.0;
        return Hsv(hue, std::max(saturation, 0.01), std::max(value, 0.01));
    }
    if (radius < inner - 4) {
        saturation = std::clamp((point.x - left - (center - inner * 0.72)) / std::max(1.0, inner * 1.44), 0.0, 1.0);
        value = std::clamp(1.0 - (point.y - top - (center - inner * 0.62)) / std::max(1.0, inner * 1.24), 0.0, 1.0);
        return Hsv(hue, saturation, value);
    }
    return std::nullopt;
}

void Refresh(HWND dialog, Session& session, bool numbers) {
    session.syncing = true;
    if (numbers) {
        SetDlgItemInt(dialog, redBox, GetRValue(session.color), FALSE);
        SetDlgItemInt(dialog, greenBox, GetGValue(session.color), FALSE);
        SetDlgItemInt(dialog, blueBox, GetBValue(session.color), FALSE);
    }
    SetDlgItemTextW(dialog, hexBox, Hex(session.color).c_str());
    session.syncing = false;
    for (const int id : {basicMap, basicGray, hueMap, hueBar, wheel, newSwatch}) {
        if (const auto control = GetDlgItem(dialog, id)) InvalidateRect(control, nullptr, FALSE);
    }
}

void SetColor(HWND dialog, Session& session, COLORREF color, bool numbers) {
    session.color = color;
    Refresh(dialog, session, numbers);
}

std::optional<COLORREF> ReadChannels(HWND dialog) {
    const int boxes[]{redBox, greenBox, blueBox};
    unsigned channels[3]{};
    for (int index = 0; index < 3; ++index) {
        std::array<wchar_t, 5> text{};
        const int length = GetDlgItemTextW(dialog, boxes[index], text.data(), static_cast<int>(text.size()));
        if (length < 1 || length > 3) return std::nullopt;
        for (int character = 0; character < length; ++character) {
            if (text[character] < L'0' || text[character] > L'9') return std::nullopt;
            channels[index] = channels[index] * 10 + text[character] - L'0';
        }
        if (channels[index] > 255) return std::nullopt;
    }
    return RGB(channels[0], channels[1], channels[2]);
}

bool PickScreen(COLORREF& color) {
    POINT point{};
    if (!GetCursorPos(&point)) return false;
    const auto dc = GetDC(nullptr);
    color = GetPixel(dc, point.x, point.y);
    ReleaseDC(nullptr, dc);
    return color != CLR_INVALID;
}

INT_PTR CALLBACK Proc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto& session = *reinterpret_cast<Session*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        for (const auto* mode : {L"RGB", L"HSV"}) SendDlgItemMessageW(dialog, modeBox, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(mode));
        SendDlgItemMessageW(dialog, modeBox, CB_SETCURSEL, 0, 0);
        for (const int id : {redBox, greenBox, blueBox}) SendDlgItemMessageW(dialog, id, EM_SETLIMITTEXT, 3, 0);
        SendDlgItemMessageW(dialog, hexBox, EM_SETLIMITTEXT, 7, 0);
        session.page = pageBasic;
        ShowPage(dialog, session.page);
        Refresh(dialog, session, true);
        InvalidateRect(GetDlgItem(dialog, oldSwatch), nullptr, FALSE);
        return TRUE;
    }
    auto* session = reinterpret_cast<Session*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!session) return FALSE;
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item.CtlID == basicMap) PaintMap(item, session->color);
        else if (item.CtlID == basicGray) {
            FillGradient(item.hDC, item.rcItem, RGB(255, 255, 255), RGB(0, 0, 0));
        } else if (item.CtlID == hueMap) PaintHueMap(item, session->color);
        else if (item.CtlID == hueBar) PaintHueBar(item, session->color);
        else if (item.CtlID == wheel) PaintWheel(item, session->color);
        else if (item.CtlID == newSwatch || item.CtlID == oldSwatch)
            PaintBlock(item.hDC, item.rcItem, item.CtlID == newSwatch ? session->color : session->original);
        else return FALSE;
        return TRUE;
    }
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_MOUSEMOVE) {
        if (message == WM_MOUSEMOVE && !(wParam & MK_LBUTTON) && GetCapture() != dialog) return FALSE;
        POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(dialog, &point);
        const auto hit = [dialog, &point](int id) {
            RECT rect{};
            const auto control = GetDlgItem(dialog, id);
            if (!control || !IsWindowVisible(control)) return false;
            GetWindowRect(control, &rect);
            if (!PtInRect(&rect, point)) return false;
            MapWindowPoints(nullptr, control, &point, 1);
            return true;
        };
        RECT bounds{};
        std::optional<COLORREF> picked;
        if (hit(basicMap)) {
            GetClientRect(GetDlgItem(dialog, basicMap), &bounds);
            picked = MapColor(bounds, point);
        } else if (hit(basicGray)) {
            GetClientRect(GetDlgItem(dialog, basicGray), &bounds);
            const int shade = 255 - std::clamp(static_cast<int>(point.x * 255 / std::max(1L, bounds.right - 1)), 0, 255);
            picked = RGB(shade, shade, shade);
        } else if (hit(hueMap)) {
            GetClientRect(GetDlgItem(dialog, hueMap), &bounds);
            picked = HueMapColor(bounds, point, session->color);
        } else if (hit(hueBar)) {
            GetClientRect(GetDlgItem(dialog, hueBar), &bounds);
            picked = HueBarColor(bounds, point, session->color);
        } else if (hit(wheel)) {
            GetClientRect(GetDlgItem(dialog, wheel), &bounds);
            picked = WheelColor(bounds, point, session->color);
        }
        if (!picked) {
            if (message == WM_LBUTTONUP && GetCapture() == dialog) ReleaseCapture();
            return FALSE;
        }
        SetColor(dialog, *session, *picked, true);
        if (message == WM_LBUTTONUP) ReleaseCapture();
        else SetCapture(dialog);
        return TRUE;
    }
    if (message != WM_COMMAND || session->syncing) return FALSE;
    const int command = LOWORD(wParam);
    if (command >= tabBasic && command <= tabAdvanced && HIWORD(wParam) == BN_CLICKED) {
        session->page = command == tabCustom ? pageCustom : command == tabAdvanced ? pageAdvanced : pageBasic;
        ShowPage(dialog, session->page);
        return TRUE;
    }
    if ((command == redBox || command == greenBox || command == blueBox) && HIWORD(wParam) == EN_CHANGE) {
        if (const auto color = ReadChannels(dialog)) SetColor(dialog, *session, *color, false);
        return TRUE;
    }
    if (command == hexBox && HIWORD(wParam) == EN_CHANGE) {
        std::array<wchar_t, 8> text{};
        GetDlgItemTextW(dialog, hexBox, text.data(), static_cast<int>(text.size()));
        if (const auto color = ParseHex(text.data())) SetColor(dialog, *session, *color, true);
        return TRUE;
    }
    if (command == eyedrop && HIWORD(wParam) == BN_CLICKED) {
        COLORREF color = 0;
        if (PickScreen(color)) SetColor(dialog, *session, color, true);
        return TRUE;
    }
    if (command == wallpaperPick && HIWORD(wParam) == BN_CLICKED) {
        if (const auto color = wallpaper::Pick(session->instance, dialog, session->monitor)) SetColor(dialog, *session, *color, true);
        return TRUE;
    }
    if (command == IDOK) { session->result = true; EndDialog(dialog, IDOK); return TRUE; }
    if (command == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    return FALSE;
}
}

std::optional<COLORREF> Edit(HINSTANCE instance, HWND owner, COLORREF color, const RECT* monitor) {
    RECT display{};
    if (monitor) display = *monitor;
    else {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &info);
        display = info.rcMonitor;
    }
    Session session{instance, color, color, display, false, false, 0};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(900), owner, Proc, reinterpret_cast<LPARAM>(&session));
    if (!session.result) return std::nullopt;
    return session.color;
}
}
