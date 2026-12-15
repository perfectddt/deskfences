#include "dialog_style.h"
#include "appearance.h"
#include "appearance_ids.h"
#include "color_picker.h"
#include "ui_theme.h"

#include <commdlg.h>

#include <array>
#include <cmath>
#include <cwchar>
#include <utility>

namespace appearance {
namespace {
struct Editor {
    HINSTANCE instance;
    RECT monitor;
    layout::Appearance current;
    std::optional<layout::Appearance> result;
    bool loading = false;
};

std::wstring Hex(COLORREF color) {
    if (color == layout::systemFenceColor) return {};
    std::array<wchar_t, 8> text{};
    std::swprintf(text.data(), text.size(), L"#%02X%02X%02X",
                  static_cast<unsigned>(GetRValue(color)), static_cast<unsigned>(GetGValue(color)),
                  static_cast<unsigned>(GetBValue(color)));
    return text.data();
}

std::optional<COLORREF> ReadColor(HWND dialog, int field) {
    std::array<wchar_t, 16> value{};
    GetDlgItemTextW(dialog, field, value.data(), static_cast<int>(value.size()));
    return ParseBackground(value.data());
}

struct ColorControl { int field; int preview; COLORREF suggested; };
constexpr std::array colorControls{
    ColorControl{IDC_FENCE_BACKGROUND, IDC_SWATCH_FENCE, RGB(52, 64, 84)},
    ColorControl{IDC_FENCE_ICON_TINT, IDC_SWATCH_TINT, RGB(255, 255, 255)},
    ColorControl{IDC_TITLE_COLOR, IDC_SWATCH_TITLE, RGB(255, 255, 255)},
    ColorControl{IDC_HEADER_BACKGROUND, IDC_SWATCH_HEADER, RGB(43, 53, 71)},
    ColorControl{IDC_HEADER_HOVER_BACKGROUND, IDC_SWATCH_HEADER_HOVER, RGB(18, 22, 31)},
    ColorControl{IDC_DIVIDER_COLOR, IDC_SWATCH_DIVIDER, RGB(104, 115, 136)}
};

void RedrawSwatch(HWND dialog, int id) {
    if (const auto control = GetDlgItem(dialog, id)) InvalidateRect(control, nullptr, FALSE);
}

void PaintSwatch(HWND dialog, const DRAWITEMSTRUCT& item, const ColorControl& control) {
    const auto value = ReadColor(dialog, control.field);
    const bool explicitColor = value && *value != layout::systemFenceColor;
    const COLORREF color = explicitColor ? *value : themes::Colors().field;
    const int saved = SaveDC(item.hDC);
    const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, color);
    FillRect(item.hDC, &item.rcItem, brush);
    SetDCBrushColor(item.hDC, themes::Colors().edge);
    FrameRect(item.hDC, &item.rcItem, brush);
    if (!explicitColor) {
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, themes::Colors().muted);
        if (const auto font = SendMessageW(dialog, WM_GETFONT, 0, 0)) SelectObject(item.hDC, reinterpret_cast<HFONT>(font));
        auto bounds = item.rcItem;
        const auto label = !value ? L"—" : control.field == IDC_FENCE_ICON_TINT ? L"原色" : L"自动";
        DrawTextW(item.hDC, label, -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    RestoreDC(item.hDC, saved);
}

void AddChoices(HWND dialog, int control, std::initializer_list<const wchar_t*> choices, WPARAM selected) {
    for (const auto* choice : choices) {
        SendDlgItemMessageW(dialog, control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice));
    }
    SendDlgItemMessageW(dialog, control, CB_SETCURSEL, selected, 0);
}

void ChooseBackground(HWND dialog, Editor& editor, int field) {
    const ColorControl* control = &colorControls.front();
    for (const auto& candidate : colorControls) if (candidate.field == field) control = &candidate;
    const auto current = ReadColor(dialog, field);
    const COLORREF start = current && *current != layout::systemFenceColor ? *current : control->suggested;
    if (const auto color = colorpicker::Edit(editor.instance, dialog, start, &editor.monitor)) {
        editor.loading = true;
        SetDlgItemTextW(dialog, field, Hex(*color).c_str());
        editor.loading = false;
        RedrawSwatch(dialog, control->preview);
        SetDlgItemTextW(dialog, IDC_APPEARANCE_STATUS, L"");
    }
}

struct FontChoice { std::wstring face; HFONT preview = nullptr; };
int CALLBACK AddFont(const LOGFONTW* font,const TEXTMETRICW*,DWORD,LPARAM data) {
    const auto combo = reinterpret_cast<HWND>(data);
    if (font->lfFaceName[0] != L'@' && SendMessageW(combo,CB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(font->lfFaceName)) == CB_ERR)
        SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(font->lfFaceName));
    return 1;
}
INT_PTR CALLBACK FontProc(HWND dialog,UINT message,WPARAM wParam,LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& choice = *reinterpret_cast<FontChoice*>(parameter);
        SetWindowLongPtrW(dialog,DWLP_USER,parameter);
        LOGFONTW query{};
        query.lfCharSet = DEFAULT_CHARSET;
        const auto dc = GetDC(dialog);
        EnumFontFamiliesExW(dc,&query,AddFont,reinterpret_cast<LPARAM>(GetDlgItem(dialog,801)),0);
        ReleaseDC(dialog,dc);
        SendDlgItemMessageW(dialog,801,CB_SELECTSTRING,-1,reinterpret_cast<LPARAM>(choice.face.c_str()));
        PostMessageW(dialog,WM_COMMAND,MAKEWPARAM(801,CBN_SELCHANGE),0);
        return TRUE;
    }
    auto* choice = reinterpret_cast<FontChoice*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!choice || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == 801 && HIWORD(wParam) == CBN_SELCHANGE) {
        wchar_t face[LF_FACESIZE]{};
        GetDlgItemTextW(dialog,801,face,LF_FACESIZE);
        const auto font = CreateFontW(-MulDiv(22,GetDpiForWindow(dialog),96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face);
        if (font) {
            SendDlgItemMessageW(dialog,802,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
            if (choice->preview) DeleteObject(choice->preview);
            choice->preview = font;
        }
        return TRUE;
    }
    if (LOWORD(wParam) == IDOK) {
        wchar_t face[LF_FACESIZE]{};
        GetDlgItemTextW(dialog,801,face,LF_FACESIZE);
        choice->face = face;
        EndDialog(dialog,IDOK);
        return TRUE;
    }
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    return FALSE;
}

struct ItemEditor {
    HINSTANCE instance;
    layout::Appearance style;
    int selected = 0;
    bool loading = false;
    std::optional<layout::Appearance> result;
};

layout::ItemStyle& CurrentItemStyle(ItemEditor& editor) {
    if (editor.selected == 1) return editor.style.managedStyle;
    if (editor.selected == 2) return editor.style.desktopStyle;
    return editor.style.referenceStyle;
}

void RefreshItemSwatches(HWND dialog) {
    RedrawSwatch(dialog,819);
    RedrawSwatch(dialog,820);
}

void ShowItemStyle(HWND dialog,ItemEditor& editor) {
    editor.loading = true;
    const auto& item = CurrentItemStyle(editor);
    SetDlgItemTextW(dialog,812,Hex(item.color).c_str());
    SetDlgItemTextW(dialog,813,Hex(item.iconTint).c_str());
    SetDlgItemTextW(dialog,814,item.font.c_str());
    SetDlgItemInt(dialog,815,item.size,FALSE);
    CheckDlgButton(dialog,816,item.bold ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dialog,817,item.italic ? BST_CHECKED : BST_UNCHECKED);
    editor.loading = false;
    RefreshItemSwatches(dialog);
}

bool ReadItemStyle(HWND dialog,ItemEditor& editor) {
    const auto color = ReadColor(dialog,812), tint = ReadColor(dialog,813);
    BOOL valid = FALSE;
    const auto size = GetDlgItemInt(dialog,815,&valid,FALSE);
    wchar_t font[LF_FACESIZE]{};
    GetDlgItemTextW(dialog,814,font,LF_FACESIZE);
    if (!color || !tint || !valid || size < 8 || size > 32) {
        SetDlgItemTextW(dialog,818,L"请检查颜色代码，以及文字大小 8–32。");
        return false;
    }
    auto& item = CurrentItemStyle(editor);
    item.color = *color;
    item.iconTint = *tint;
    item.size = size;
    item.font = font;
    item.bold = IsDlgButtonChecked(dialog,816) == BST_CHECKED;
    item.italic = IsDlgButtonChecked(dialog,817) == BST_CHECKED;
    return true;
}

INT_PTR CALLBACK ItemsProc(HWND dialog,UINT message,WPARAM wParam,LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        auto& editor = *reinterpret_cast<ItemEditor*>(parameter);
        SetWindowLongPtrW(dialog,DWLP_USER,parameter);
        AddChoices(dialog,811,{L"引用文件（Ctrl 拖入）",L"围栏文件（Alt 拖入）",L"桌面文件（直接拖入）"},0);
        SendDlgItemMessageW(dialog,812,EM_SETLIMITTEXT,7,0);
        SendDlgItemMessageW(dialog,813,EM_SETLIMITTEXT,7,0);
        SendDlgItemMessageW(dialog,814,EM_SETLIMITTEXT,LF_FACESIZE-1,0);
        ShowItemStyle(dialog,editor);
        CheckDlgButton(dialog,836,editor.style.imageThumbnails ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    auto* editor = reinterpret_cast<ItemEditor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!editor) return FALSE;
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(parameter);
        if (item.CtlID != 819 && item.CtlID != 820) return FALSE;
        const auto color = ReadColor(dialog,item.CtlID == 819 ? 812 : 813);
        SetDCBrushColor(item.hDC,color && *color != layout::systemFenceColor ? *color : RGB(115,126,145));
        FillRect(item.hDC,&item.rcItem,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return TRUE;
    }
    if (message != WM_COMMAND || editor->loading) return FALSE;
    const auto command = LOWORD(wParam);
    if ((command == 819 || command == 820 || command == 832 || command == 833) && HIWORD(wParam) == (command >= 832 ? BN_CLICKED : STN_CLICKED)) {
        const int field = command == 820 || command == 833 ? 813 : 812;
        const auto current = ReadColor(dialog, field);
        const COLORREF start = current && *current != layout::systemFenceColor ? *current : RGB(230,235,245);
        if (const auto color = colorpicker::Edit(editor->instance, dialog, start)) {
            SetDlgItemTextW(dialog, field, Hex(*color).c_str());
            SetDlgItemTextW(dialog,818,L"");
        }
        return TRUE;
    }
    if (command == 811 && HIWORD(wParam) == CBN_SELCHANGE) {
        const int selected = static_cast<int>(SendDlgItemMessageW(dialog,811,CB_GETCURSEL,0,0));
        if (!ReadItemStyle(dialog,*editor)) {
            SendDlgItemMessageW(dialog,811,CB_SETCURSEL,editor->selected,0);
            return TRUE;
        }
        editor->selected = selected >= 0 && selected <= 2 ? selected : 0;
        ShowItemStyle(dialog,*editor);
        return TRUE;
    }
    if ((command == 812 || command == 813) && HIWORD(wParam) == EN_CHANGE) {
        InvalidateRect(GetDlgItem(dialog,command == 812 ? 819 : 820),nullptr,FALSE);
        return TRUE;
    }
    if (command == 824) {
        wchar_t face[LF_FACESIZE]{};
        GetDlgItemTextW(dialog,814,face,LF_FACESIZE);
        FontChoice choice{face[0] ? face : L"Segoe UI"};
        if (ui::ShowDialog(editor->instance,MAKEINTRESOURCEW(800),dialog,FontProc,reinterpret_cast<LPARAM>(&choice)) == IDOK)
            SetDlgItemTextW(dialog,814,choice.face.c_str());
        if (choice.preview) DeleteObject(choice.preview);
        return TRUE;
    }
    if (command == IDOK && ReadItemStyle(dialog,*editor)) {
        editor->style.imageThumbnails = IsDlgButtonChecked(dialog,836) == BST_CHECKED;
        editor->result = editor->style;
        EndDialog(dialog,IDOK);
        return TRUE;
    }
    if (command == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
    return FALSE;
}

INT_PTR CALLBACK EditProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* editor = reinterpret_cast<Editor*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(editor));
        SendDlgItemMessageW(dialog, IDC_FENCE_NAME, EM_SETLIMITTEXT, layout::maxFenceNameLength, 0);
        SendDlgItemMessageW(dialog, IDC_FENCE_BACKGROUND, EM_SETLIMITTEXT, 7, 0);
        SendDlgItemMessageW(dialog, IDC_FENCE_ICON_TINT, EM_SETLIMITTEXT, 7, 0);
        SendDlgItemMessageW(dialog, IDC_FENCE_OPACITY, EM_SETLIMITTEXT, 3, 0);
        SetDlgItemTextW(dialog, IDC_FENCE_NAME, editor->current.name.c_str());
        SetDlgItemTextW(dialog, IDC_FENCE_BACKGROUND, Hex(editor->current.background).c_str());
        SetDlgItemTextW(dialog, IDC_FENCE_ICON_TINT, Hex(editor->current.iconTint).c_str());
        for (const int control : {IDC_FENCE_ICON_SIZE, IDC_TITLE_SIZE, IDC_FENCE_RADIUS, IDC_HEADER_HEIGHT})
            SendDlgItemMessageW(dialog, control, EM_SETLIMITTEXT, 2, 0);
        SendDlgItemMessageW(dialog, IDC_TITLE_COLOR, EM_SETLIMITTEXT, 7, 0);
        SendDlgItemMessageW(dialog, IDC_HEADER_BACKGROUND, EM_SETLIMITTEXT, 7, 0);
        SendDlgItemMessageW(dialog, IDC_HEADER_HOVER_BACKGROUND, EM_SETLIMITTEXT, 7, 0);
        SendDlgItemMessageW(dialog, IDC_TITLE_FONT, EM_SETLIMITTEXT, LF_FACESIZE - 1, 0);
        SetDlgItemInt(dialog, IDC_HEADER_HEIGHT, editor->current.headerHeight, FALSE);
        SetDlgItemInt(dialog, IDC_HEADER_OPACITY, 100 - editor->current.headerOpacity, FALSE);
        SetDlgItemInt(dialog, IDC_HEADER_HOVER_OPACITY, editor->current.headerHoverOpacity, FALSE);
        SetDlgItemInt(dialog, IDC_ROLLUP_DURATION, editor->current.rollupDuration, FALSE);
        SetDlgItemInt(dialog, IDC_HEADER_HOVER_DURATION, editor->current.headerHoverDuration, FALSE);
        SetDlgItemInt(dialog, IDC_DIVIDER_WIDTH, editor->current.dividerWidth, FALSE);
        SendDlgItemMessageW(dialog, IDC_HEADER_OPACITY, EM_SETLIMITTEXT, 3, 0);
        SendDlgItemMessageW(dialog, IDC_HEADER_HOVER_OPACITY, EM_SETLIMITTEXT, 3, 0);
        SendDlgItemMessageW(dialog, IDC_ROLLUP_DURATION, EM_SETLIMITTEXT, 4, 0);
        SendDlgItemMessageW(dialog, IDC_HEADER_HOVER_DURATION, EM_SETLIMITTEXT, 4, 0);
        SendDlgItemMessageW(dialog, IDC_DIVIDER_WIDTH, EM_SETLIMITTEXT, 1, 0);
        SendDlgItemMessageW(dialog, IDC_DIVIDER_COLOR, EM_SETLIMITTEXT, 7, 0);
        SetDlgItemTextW(dialog, IDC_DIVIDER_COLOR, Hex(editor->current.dividerColor).c_str());
        SetDlgItemTextW(dialog, IDC_HEADER_BACKGROUND, Hex(editor->current.headerBackground).c_str());
        SetDlgItemTextW(dialog, IDC_HEADER_HOVER_BACKGROUND, Hex(editor->current.headerHoverBackground).c_str());
        SetDlgItemTextW(dialog, IDC_TITLE_FONT, editor->current.titleFont.c_str());
        SetDlgItemInt(dialog, IDC_FENCE_ICON_SIZE, editor->current.iconSize, FALSE);
        SetDlgItemInt(dialog, IDC_FENCE_OPACITY, editor->current.opacity, FALSE);
        AddChoices(dialog, IDC_FENCE_MATERIAL, {L"壁纸毛玻璃", L"系统云母", L"纯色"}, static_cast<WPARAM>(editor->current.material));
        AddChoices(dialog, IDC_TITLE_ALIGNMENT, {L"左对齐", L"居中", L"右对齐"}, static_cast<WPARAM>(editor->current.titleAlignment));
        AddChoices(dialog, IDC_TITLE_VISIBILITY, {L"决不", L"鼠标悬停", L"始终"}, static_cast<WPARAM>(editor->current.titleVisibility));
        AddChoices(dialog, IDC_FENCE_CORNERS, {L"直角", L"圆角", L"iOS 风格连续曲线"}, static_cast<WPARAM>(editor->current.corners));
        AddChoices(dialog, IDC_HEADER_POSITION, {L"围栏上方", L"围栏下方"}, editor->current.headerAtBottom ? 1 : 0);
        AddChoices(dialog, IDC_ROLLUP_MOTION, {L"匀速", L"先快后慢", L"先慢后快", L"两头慢"},
                   static_cast<WPARAM>(editor->current.rollupMotion));
        SetDlgItemTextW(dialog, IDC_TITLE_COLOR, Hex(editor->current.titleColor).c_str());
        SetDlgItemInt(dialog, IDC_TITLE_SIZE, editor->current.titleSize, FALSE);
        SetDlgItemInt(dialog, IDC_FENCE_RADIUS, editor->current.radius, FALSE);
        CheckDlgButton(dialog, IDC_FENCE_IDLE_FADE, editor->current.fadeWhenIdle ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_TITLE_BOLD, editor->current.titleBold ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_TITLE_ITALIC, editor->current.titleItalic ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_FENCE_PATH, editor->current.fullPath ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_FENCE_HOVER, editor->current.expandOnHover ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_FENCE_HINT, editor->current.hideRollupHint ? BST_CHECKED : BST_UNCHECKED);
        for (const auto& color : colorControls) RedrawSwatch(dialog, color.preview);
        return TRUE;
    }
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        for (const auto& color : colorControls) {
            if (wParam != static_cast<WPARAM>(color.preview)) continue;
            PaintSwatch(dialog, item, color);
            return TRUE;
        }
    }
    if (message != WM_COMMAND || !editor) return FALSE;
    switch (LOWORD(wParam)) {
    case IDC_SWATCH_FENCE: case IDC_SWATCH_TINT: case IDC_SWATCH_TITLE: case IDC_SWATCH_HEADER:
    case IDC_SWATCH_HEADER_HOVER: case IDC_SWATCH_DIVIDER:
        if (HIWORD(wParam) == STN_CLICKED) {
            for (const auto& color : colorControls) if (color.preview == LOWORD(wParam)) ChooseBackground(dialog, *editor, color.field);
        }
        return TRUE;
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case IDC_FENCE_COLOR_PICKER:
        ChooseBackground(dialog, *editor, IDC_FENCE_BACKGROUND);
        return TRUE;
    case IDC_FENCE_ICON_PICKER:
        ChooseBackground(dialog, *editor, IDC_FENCE_ICON_TINT);
        return TRUE;
    case IDC_TITLE_CHOOSE:
        ChooseBackground(dialog, *editor, IDC_TITLE_COLOR);
        return TRUE;
    case IDC_HEADER_CHOOSE:
        ChooseBackground(dialog, *editor, IDC_HEADER_BACKGROUND);
        return TRUE;
    case IDC_HEADER_HOVER_CHOOSE:
        ChooseBackground(dialog, *editor, IDC_HEADER_HOVER_BACKGROUND);
        return TRUE;
    case IDC_DIVIDER_PICKER:
        ChooseBackground(dialog, *editor, IDC_DIVIDER_COLOR);
        return TRUE;
    case IDC_TITLE_FONT_PICKER: {
        wchar_t face[LF_FACESIZE]{};
        GetDlgItemTextW(dialog,IDC_TITLE_FONT,face,LF_FACESIZE);
        FontChoice choice{face[0] ? face : L"Microsoft YaHei UI"};
        if (ui::ShowDialog(editor->instance,MAKEINTRESOURCEW(800),dialog,FontProc,reinterpret_cast<LPARAM>(&choice)) == IDOK)
            SetDlgItemTextW(dialog,IDC_TITLE_FONT,choice.face.c_str());
        if (choice.preview) DeleteObject(choice.preview);
        return TRUE;
    }
    case IDOK: {
        std::array<wchar_t, layout::maxFenceNameLength + 1> name{};
        std::array<wchar_t, 8> hex{};
        std::array<wchar_t, 8> tintHex{};
        GetDlgItemTextW(dialog, IDC_FENCE_NAME, name.data(), static_cast<int>(name.size()));
        GetDlgItemTextW(dialog, IDC_FENCE_BACKGROUND, hex.data(), static_cast<int>(hex.size()));
        GetDlgItemTextW(dialog, IDC_FENCE_ICON_TINT, tintHex.data(), static_cast<int>(tintHex.size()));
        const auto color = ParseBackground(hex.data());
        const auto tint = ParseBackground(tintHex.data());
        BOOL sizeValid{}, titleValid{}, radiusValid{};
        const auto iconSize = GetDlgItemInt(dialog, IDC_FENCE_ICON_SIZE, &sizeValid, FALSE);
        const auto titleSize = GetDlgItemInt(dialog, IDC_TITLE_SIZE, &titleValid, FALSE);
        const auto radius = GetDlgItemInt(dialog, IDC_FENCE_RADIUS, &radiusValid, FALSE);
        const auto titleColor = ReadColor(dialog, IDC_TITLE_COLOR);
        BOOL heightValid{};
        const auto height = GetDlgItemInt(dialog, IDC_HEADER_HEIGHT, &heightValid, FALSE);
        const auto headerBackground = ReadColor(dialog, IDC_HEADER_BACKGROUND);
        const auto headerHover = ReadColor(dialog, IDC_HEADER_HOVER_BACKGROUND);
        const auto dividerColor = ReadColor(dialog, IDC_DIVIDER_COLOR);
        BOOL dividerValid{}, headerOpacityValid{}, hoverOpacityValid{}, durationValid{}, shadeValid{};
        const auto divider = GetDlgItemInt(dialog, IDC_DIVIDER_WIDTH, &dividerValid, FALSE);
        const auto headerOpacity = GetDlgItemInt(dialog, IDC_HEADER_OPACITY, &headerOpacityValid, FALSE);
        const auto hoverOpacity = GetDlgItemInt(dialog, IDC_HEADER_HOVER_OPACITY, &hoverOpacityValid, FALSE);
        const auto duration = GetDlgItemInt(dialog, IDC_ROLLUP_DURATION, &durationValid, FALSE);
        const auto shadeDuration = GetDlgItemInt(dialog, IDC_HEADER_HOVER_DURATION, &shadeValid, FALSE);
        const auto position = SendDlgItemMessageW(dialog, IDC_HEADER_POSITION, CB_GETCURSEL, 0, 0);
        const auto motion = SendDlgItemMessageW(dialog, IDC_ROLLUP_MOTION, CB_GETCURSEL, 0, 0);
        std::array<wchar_t, LF_FACESIZE> font{};
        GetDlgItemTextW(dialog, IDC_TITLE_FONT, font.data(), LF_FACESIZE);
        const auto material = SendDlgItemMessageW(dialog, IDC_FENCE_MATERIAL, CB_GETCURSEL, 0, 0);
        BOOL valid = FALSE;
        const auto opacity = GetDlgItemInt(dialog, IDC_FENCE_OPACITY, &valid, FALSE);
        if (!color || !tint || !titleColor || !headerBackground || !headerHover || !dividerColor || !heightValid ||
            !dividerValid || divider > 8 || !headerOpacityValid || headerOpacity > 100 ||
            !hoverOpacityValid || hoverOpacity > 100 || !durationValid || duration < 40 || duration > 1000 ||
            !shadeValid || shadeDuration < 40 || shadeDuration > 1000 ||
            position < 0 || position > 1 || motion < 0 || motion > static_cast<LRESULT>(layout::RollupMotion::Smooth) ||
            (height != 0 && (height < 24 || height > 84)) || !sizeValid || iconSize < 16 || iconSize > layout::maxIconSize ||
            !titleValid || titleSize < 11 || titleSize > 32 || !radiusValid || radius > 48 ||
            !valid || opacity < layout::minimumOpacity || opacity > layout::maximumOpacity || material < 0 ||
            material > static_cast<LRESULT>(layout::Material::Solid)) {
            SetDlgItemTextW(dialog, IDC_APPEARANCE_STATUS, L"请检查色值、字大小 11–32 及各项数值范围。");
            return TRUE;
        }
        std::wstring value(name.data());
        constexpr std::wstring_view spaces = L" \t\u3000";
        const auto start = value.find_first_not_of(spaces);
        value = start == value.npos ? std::wstring{} :
            value.substr(start, value.find_last_not_of(spaces) - start + 1);
        auto style = editor->current;
        style.name = std::move(value);
        style.background = *color;
        style.opacity = opacity;
        style.iconSize = iconSize;
        style.iconTint = *tint;
        const auto checked = [dialog](int control) { return IsDlgButtonChecked(dialog, control) == BST_CHECKED; };
        const auto choice = [dialog](int control) { return SendDlgItemMessageW(dialog, control, CB_GETCURSEL, 0, 0); };
        style.fadeWhenIdle = checked(IDC_FENCE_IDLE_FADE);
        style.material = static_cast<layout::Material>(material);
        style.titleAlignment = static_cast<layout::TitleAlignment>(choice(IDC_TITLE_ALIGNMENT));
        style.titleVisibility = static_cast<layout::TitleVisibility>(choice(IDC_TITLE_VISIBILITY));
        style.corners = static_cast<layout::Corners>(choice(IDC_FENCE_CORNERS));
        style.radius = radius;
        style.titleColor = *titleColor;
        style.titleSize = titleSize;
        style.titleBold = checked(IDC_TITLE_BOLD);
        style.titleItalic = checked(IDC_TITLE_ITALIC);
        style.fullPath = checked(IDC_FENCE_PATH);
        style.expandOnHover = checked(IDC_FENCE_HOVER);
        style.hideRollupHint = checked(IDC_FENCE_HINT);
        style.headerHeight = height;
        style.headerBackground = *headerBackground;
        style.headerHoverBackground = *headerHover;
        style.headerHoverOpacity = hoverOpacity;
        style.headerAtBottom = position == 1;
        style.rollupDuration = duration;
        style.headerHoverDuration = shadeDuration;
        style.rollupMotion = static_cast<layout::RollupMotion>(motion);
        style.dividerColor = *dividerColor;
        style.dividerWidth = divider;
        style.headerOpacity = 100 - headerOpacity;
        style.titleFont = font.data();
        editor->result = std::move(style);
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    default:
        return FALSE;
    }
}
}

std::optional<COLORREF> ParseBackground(std::wstring_view text) {
    if (text.empty()) return layout::systemFenceColor;
    if (text.starts_with(L'#')) text.remove_prefix(1);
    if (text.size() != 6) return std::nullopt;
    std::uint32_t hex = 0;
    for (auto character : text) {
        if (character >= L'0' && character <= L'9') {
            hex = hex * 16 + character - L'0';
        } else {
            if (character >= L'A' && character <= L'F') character += L'a' - L'A';
            if (character < L'a' || character > L'f') return std::nullopt;
            hex = hex * 16 + character - L'a' + 10;
        }
    }
    return RGB((hex >> 16) & 255, (hex >> 8) & 255, hex & 255);
}

COLORREF TextColor(COLORREF background) {
    const auto channel = [](BYTE value) {
        const double srgb = value / 255.0;
        return srgb <= 0.04045 ? srgb / 12.92 : std::pow((srgb + 0.055) / 1.055, 2.4);
    };
    const double luminance = 0.2126 * channel(GetRValue(background)) +
                             0.7152 * channel(GetGValue(background)) +
                             0.0722 * channel(GetBValue(background));
    return luminance > 0.179 ? RGB(0, 0, 0) : RGB(255, 255, 255);
}

std::uint32_t IdleOpacity(std::uint32_t configured) {
    return (configured * 40 + 50) / 100;
}

std::uint32_t FadeOpacity(std::uint32_t from, std::uint32_t to, ULONGLONG elapsed) {
    if (elapsed >= fadeDuration) return to;
    return static_cast<std::uint32_t>((from * (fadeDuration - elapsed) +
        to * elapsed + fadeDuration / 2) / fadeDuration);
}

bool ApplyOpacity(HWND window, std::uint32_t percent) {
    // Layered children of the desktop view stop being drawn once they are taller
    // than a title bar. Keep the saved opacity, but paint those fences opaque.
    if (GetParent(window)) percent = layout::maximumOpacity;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    const bool layered = percent < layout::maximumOpacity;
    const LONG_PTR changed = layered ? style | WS_EX_LAYERED : style & ~WS_EX_LAYERED;
    if (changed != style) {
        SetLastError(ERROR_SUCCESS);
        if (!SetWindowLongPtrW(window, GWL_EXSTYLE, changed) && GetLastError() != ERROR_SUCCESS) return false;
    }
    if (layered && !SetLayeredWindowAttributes(window, 0,
                     static_cast<BYTE>((percent * 255 + 50) / 100), LWA_ALPHA)) {
        if (changed != style) SetWindowLongPtrW(window, GWL_EXSTYLE, style);
        return false;
    }
    if (!layered && changed != style) {
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    return true;
}

std::optional<layout::Appearance> Edit(HINSTANCE instance, HWND owner, const layout::Appearance& current) {
    MONITORINFO display{};
    display.cbSize = sizeof(display);
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &display);
    Editor editor{instance, display.rcMonitor, current, {}};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_FENCE_APPEARANCE), owner, EditProc,
                    reinterpret_cast<LPARAM>(&editor));
    return std::move(editor.result);
}

std::optional<layout::Appearance> EditItems(HINSTANCE instance,HWND owner,const layout::Appearance& current) {
    ItemEditor editor{instance,current,0,false,{}};
    ui::ShowDialog(instance,MAKEINTRESOURCEW(IDD_ITEM_APPEARANCE),owner,ItemsProc,reinterpret_cast<LPARAM>(&editor));
    return std::move(editor.result);
}

bool RollupHint(HINSTANCE instance, HWND owner) {
    const auto dialog = [](HWND window, UINT message, WPARAM wParam, LPARAM) -> INT_PTR {
        if (message == WM_INITDIALOG) return TRUE;
        if (message == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
            EndDialog(window, IsDlgButtonChecked(window, IDC_ROLLUP_DISMISS) == BST_CHECKED);
            return TRUE;
        }
        return FALSE;
    };
    return ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_ROLLUP_HINT), owner, dialog, 0) == TRUE;
}
}
