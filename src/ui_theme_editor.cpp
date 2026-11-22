#include "ui_theme.h"
#include "color_picker.h"
#include "dialog_style.h"

namespace themes {
namespace {
struct Editor {
    HINSTANCE instance;
    const std::filesystem::path& file;
    Config choice;
};

COLORREF& Target(HWND dialog, Editor& editor) {
    const auto index = SendDlgItemMessageW(dialog, 882, CB_GETCURSEL, 0, 0);
    const auto selected = index >= 0 && static_cast<std::size_t>(index) < slots.size() ? index : 0;
    return editor.choice.colors.*slots[selected].member;
}

void RefreshColor(HWND dialog, const Editor& editor) {
    SendDlgItemMessageW(dialog, 881, CB_SETCURSEL, static_cast<unsigned>(editor.choice.preset), 0);
    InvalidateRect(GetDlgItem(dialog, 884), nullptr, FALSE);
    InvalidateRect(GetDlgItem(dialog, 891), nullptr, FALSE);
}

void PaintPreview(const DRAWITEMSTRUCT& item, const Palette& colors) {
    const RECT& preview = item.rcItem;
    auto dpi = GetDpiForWindow(item.hwndItem);
    if (!dpi) dpi = 96;
    const auto scale = [dpi](int value) { return MulDiv(value, dpi, 96); };
    SetDCBrushColor(item.hDC, colors.card);
    SetDCPenColor(item.hDC, colors.edge);
    SelectObject(item.hDC, GetStockObject(DC_BRUSH));
    SelectObject(item.hDC, GetStockObject(DC_PEN));
    RoundRect(item.hDC, preview.left, preview.top, preview.right, preview.bottom, scale(12), scale(12));
    RECT text = preview;
    text.left += scale(16);
    text.right -= scale(56);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, colors.ink);
    SelectObject(item.hDC, reinterpret_cast<HFONT>(SendMessageW(item.hwndItem, WM_GETFONT, 0, 0)));
    DrawTextW(item.hDC, L"主题预览  ·  设置卡片与文字", -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    const int middle = (preview.top + preview.bottom) / 2;
    const RECT accent{preview.right - scale(42), middle - scale(8), preview.right - scale(16), middle + scale(8)};
    SetDCBrushColor(item.hDC, colors.accent);
    FillRect(item.hDC, &accent, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

INT_PTR CALLBACK Proc(HWND dialog, UINT message, WPARAM wParam, LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<Editor*>(parameter);
        SetWindowLongPtrW(dialog, DWLP_USER, parameter);
        for (const auto* label : {L"DeskBox 深色", L"明亮", L"石墨灰", L"自定义"})
            SendDlgItemMessageW(dialog, 881, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        for (const auto& slot : slots)
            SendDlgItemMessageW(dialog, 882, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(slot.name));
        SendDlgItemMessageW(dialog, 882, CB_SETCURSEL, 0, 0);
        RefreshColor(dialog, editor);
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!editor) return FALSE;
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(parameter);
        if (item.CtlID != 884 && item.CtlID != 891) return FALSE;
        const int saved = SaveDC(item.hDC);
        if (item.CtlID == 884) {
            SetDCBrushColor(item.hDC, Target(dialog, *editor));
            FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        } else PaintPreview(item, editor->choice.colors);
        RestoreDC(item.hDC, saved);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    const auto command = LOWORD(wParam);
    if (command == 881 && HIWORD(wParam) == CBN_SELCHANGE) {
        const auto preset = SendDlgItemMessageW(dialog, 881, CB_GETCURSEL, 0, 0);
        if (preset < 0 || preset > 3) return TRUE;
        editor->choice.preset = static_cast<Preset>(preset);
        if (preset < 3) editor->choice.colors = PresetColors(editor->choice.preset);
        RefreshColor(dialog, *editor);
        return TRUE;
    }
    if (command == 882 && HIWORD(wParam) == CBN_SELCHANGE) {
        RefreshColor(dialog, *editor);
        return TRUE;
    }
    if ((command == 894 && HIWORD(wParam) == BN_CLICKED) || (command == 884 && HIWORD(wParam) == STN_CLICKED)) {
        const auto previous = Target(dialog, *editor);
        if (const auto color = colorpicker::Edit(editor->instance, dialog, previous); color && *color != previous) {
            Target(dialog, *editor) = *color;
            editor->choice.preset = Preset::Custom;
            RefreshColor(dialog, *editor);
            SetDlgItemTextW(dialog, 892, L"点击应用主题后保存配色。");
        }
        return TRUE;
    }
    if (command == 893) {
        editor->choice = {};
        RefreshColor(dialog, *editor);
        return TRUE;
    }
    if (command == IDOK) {
        if (!Save(editor->file, editor->choice)) {
            SetDlgItemTextW(dialog, 892, L"主题保存失败，请检查数据目录。");
            return TRUE;
        }
        ui::RefreshTheme(GetAncestor(dialog, GA_ROOT));
        SetDlgItemTextW(dialog, 892, L"主题已应用，下次启动自动使用。");
        return TRUE;
    }
    if (command == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    return FALSE;
}
}

void Edit(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile) {
    Editor editor{instance, layoutFile, Current()};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(880), owner, Proc, reinterpret_cast<LPARAM>(&editor));
}
}
