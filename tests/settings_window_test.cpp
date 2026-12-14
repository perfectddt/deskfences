#include "settings.h"
#include "dialog_style.h"
#include "appearance.h"
#include "appearance_ids.h"
#include "ui_theme.h"
#include "peek_shortcut.h"
#include "desktop_pages.h"
#include <commctrl.h>
#include <utility>
#include <iostream>

namespace {
struct Run {
    HWND host = nullptr;
    unsigned opened = 0;
    bool passed = true;
};

void Animate() {
    const auto until=GetTickCount64()+210;
    while (GetTickCount64() < until) {
        MSG message{};
        while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        MsgWaitForMultipleObjects(0,nullptr,FALSE,5,QS_ALLINPUT);
    }
}
bool Centered(HWND edit) {
    RECT outer{},client{};
    GetWindowRect(edit,&outer);
    GetClientRect(edit,&client);
    MapWindowPoints(edit,nullptr,reinterpret_cast<POINT*>(&client),2);
    return std::abs((client.top-outer.top)-(outer.bottom-client.bottom)) <= 1 &&
        client.left > outer.left && client.right < outer.right;
}
bool InputSizes(HWND edit) {
    const auto previous=reinterpret_cast<HFONT>(SendMessageW(edit,WM_GETFONT,0,0));
    RECT bounds{};
    GetWindowRect(edit,&bounds);
    bool passed=true;
    for (const int dpi : {96,144,192}) {
        const auto font=CreateFontW(-MulDiv(14,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        SetWindowPos(edit,nullptr,0,0,160,MulDiv(32,dpi,96),SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        passed=passed && Centered(edit);
        SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(previous),FALSE);
        DeleteObject(font);
    }
    SetWindowPos(edit,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return passed;
}

// Measure the visible face independently from the native control's bounds.
std::pair<int,int> PaintedBand(HWND control) {
    RECT client{};
    GetClientRect(control,&client);
    POINT origin{};
    ClientToScreen(control,&origin);
    const auto dc=CreateCompatibleDC(nullptr);
    const auto screen=GetDC(nullptr);
    const auto bitmap=CreateCompatibleBitmap(screen,client.right,client.bottom);
    ReleaseDC(nullptr,screen);
    const auto previous=SelectObject(dc,bitmap);
    SendMessageW(control,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    int top=client.bottom, bottom=0;
    for (int y=0; y<client.bottom; ++y) {
        const auto color=GetPixel(dc,client.right / 2,y);
        if (color == CLR_INVALID || color == themes::Colors().card) continue;
        top=std::min(top,y);
        bottom=y+1;
    }
    SelectObject(dc,previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return {origin.y+top,origin.y+bottom};
}

bool CheckDesktopPageBands(HWND page) {
    const std::pair<int,int> rows[]{{708,714},{709,710},{709,711}};
    bool passed=true;
    for (const auto& [comboId,buttonId] : rows) {
        const auto combo=GetDlgItem(page,comboId);
        const auto button=GetDlgItem(page,buttonId);
        if (!combo || !button) return false;
        RECT comboBounds{},buttonBounds{};
        GetWindowRect(combo,&comboBounds);
        GetWindowRect(button,&buttonBounds);
        const auto [comboTop,comboBottom]=PaintedBand(combo);
        const auto [buttonTop,buttonBottom]=PaintedBand(button);
        const bool aligned=comboBounds.top == buttonBounds.top && comboBounds.bottom == buttonBounds.bottom &&
            comboTop == buttonTop && comboBottom == buttonBottom && buttonBottom > buttonTop;
        if (!aligned) std::cerr << "Combo " << comboId << " window " << comboBounds.top << '-' << comboBounds.bottom
            << " painted " << comboTop << '-' << comboBottom << "; button " << buttonId << " window "
            << buttonBounds.top << '-' << buttonBounds.bottom << " painted " << buttonTop << '-' << buttonBottom << '\n';
        passed=aligned && passed;
    }
    const auto bounds=[page](int id) {
        RECT rect{};
        GetWindowRect(GetDlgItem(page,id),&rect);
        return rect;
    };
    const auto monitor=bounds(708), current=bounds(709), leftAction=bounds(710), rightAction=bounds(711);
    const auto monitorLabel=bounds(718), countLabel=bounds(719), range=bounds(720), currentLabel=bounds(721);
    const auto count=bounds(713), close=bounds(IDCANCEL), hint=bounds(712);
    const auto sameBand=[](const RECT& a,const RECT& b) { return a.top==b.top && a.bottom==b.bottom; };
    const bool grid=monitor.left==current.left && monitor.right==current.right &&
        monitorLabel.left==currentLabel.left && hint.left==monitorLabel.left &&
        range.right==rightAction.right && hint.right==rightAction.right && close.right==rightAction.right &&
        leftAction.left==countLabel.left && leftAction.right-leftAction.left==rightAction.right-rightAction.left &&
        sameBand(monitorLabel,monitor) && sameBand(countLabel,monitor) && sameBand(count,monitor) &&
        sameBand(range,monitor) && sameBand(currentLabel,current);
    if (!grid) {
        std::cerr << "Desktop page rows must stay on the shared grid and use equal height bands.\n";
        for (int id : {708,709,710,711,718,719,720,721,713,IDCANCEL,712}) {
            const auto r=bounds(id);
            std::cerr << id << ' ' << r.left << ',' << r.top << ' ' << r.right << ',' << r.bottom << '\n';
        }
    }
    return passed && grid;
}

bool CheckAppearanceGrid(HWND page) {
    const auto bounds = [page](int id) {
        RECT result{};
        GetWindowRect(id ? GetDlgItem(page, id) : page, &result);
        return result;
    };
    const auto within = [](const RECT& inner, const RECT& outer) {
        return inner.left > outer.left && inner.top > outer.top &&
            inner.right < outer.right && inner.bottom < outer.bottom;
    };
    const auto sameRow = [](const RECT& a, const RECT& b) { return a.top == b.top && a.bottom == b.bottom; };
    const auto card = bounds(0);
    const int pad = MulDiv(16, GetDpiForWindow(page), 96);
    bool passed = true;
    if (GetDlgItem(page, IDC_FENCE_PROPERTIES_FRAME)) {
        const auto properties = bounds(IDC_FENCE_PROPERTIES_FRAME);
        const auto outline = bounds(IDC_TITLE_OUTLINE_FRAME);
        const auto rollup = bounds(IDC_MOUSE_ROLLUP_FRAME);
        passed = properties.left == card.left + pad && outline.right == card.right - pad &&
            properties.top == card.top + pad && outline.top == properties.top &&
            properties.right < outline.left && outline.left == rollup.left && outline.right == rollup.right &&
            outline.bottom < rollup.top && rollup.bottom < bounds(IDCANCEL).top &&
            within(bounds(IDC_FENCE_NAME), properties) && within(bounds(IDC_DIVIDER_PICKER), properties) &&
            within(bounds(IDC_HEADER_CHOOSE), outline) && within(bounds(IDC_FENCE_IDLE_FADE), rollup);
    } else if (GetDlgItem(page, IDC_ITEM_APPEARANCE_FRAME)) {
        const auto frame = bounds(IDC_ITEM_APPEARANCE_FRAME);
        const auto textSwatch = bounds(819), iconSwatch = bounds(820), textColor = bounds(832), iconColor = bounds(833);
        const auto font = bounds(814), fontSize = bounds(815), fontButton = bounds(824);
        const auto divider = bounds(IDC_ITEM_APPEARANCE_DIVIDER);
        passed = divider.right - divider.left == 1 && within(divider, frame) &&
            divider.left > textColor.right && divider.right < iconSwatch.left &&
            divider.top < textSwatch.top && divider.bottom > font.bottom &&
            SendDlgItemMessageW(page, 811, CB_GETCOUNT, 0, 0) == 3 &&
            frame.left == card.left + pad && frame.right == card.right - pad &&
            frame.bottom < bounds(IDCANCEL).top && frame.right == bounds(IDCANCEL).right &&
            sameRow(textSwatch, iconSwatch) && sameRow(textColor, iconColor) && sameRow(textSwatch, textColor) &&
            textSwatch.right < textColor.left && textColor.right < iconSwatch.left && iconSwatch.right < iconColor.left &&
            sameRow(font, fontSize) && sameRow(font, fontButton) && sameRow(font, bounds(816)) && sameRow(font, bounds(817)) &&
            font.left == textSwatch.left && fontSize.left == iconSwatch.left && fontButton.right < fontSize.left &&
            within(textSwatch, frame) && within(iconColor, frame) && within(bounds(817), frame);
    }
    if (!passed) std::cerr << "Appearance page margins, frame clearance or row alignment differs from the shared grid.\n";
    return passed;
}

void CheckPage(HWND host,Run& run) {
    const auto child = static_cast<HWND>(GetPropW(host,L"DeskFences.SettingsChild"));
    run.passed = run.passed && child && IsWindowVisible(host) && IsWindowVisible(child) &&
        IsWindowEnabled(host) && GetParent(child) == host;
    RECT origin{},page{};
    GetWindowRect(child,&page);
    MapWindowPoints(host,nullptr,reinterpret_cast<POINT*>(&origin),2);
    run.passed=run.passed && page.left-origin.left == MulDiv(224,GetDpiForWindow(host),96);
    run.passed=CheckAppearanceGrid(child) && run.passed;
    if (GetDlgItem(child,708)) {
        run.passed=CheckDesktopPageBands(child) && run.passed;
        if (run.opened == 1) {
            const auto combo=GetDlgItem(child,709);
            SendMessageW(combo,WM_KEYDOWN,VK_F4,0);
            const bool opens=SendMessageW(combo,CB_GETDROPPEDSTATE,0,0) != 0;
            SendMessageW(combo,CB_SHOWDROPDOWN,FALSE,0);
            const bool hasSelection=SendMessageW(combo,CB_GETCURSEL,0,0) == 0;
            if (!opens || !hasSelection) std::cerr << "The current page dropdown must open and retain its selection.\n";
            run.passed=run.passed && opens && hasSelection;
        }
    }
    if (run.opened == 1) {
        RECT expanded{},collapsed{},pageBefore{},pageAfter{};
        GetWindowRect(GetDlgItem(host,601),&expanded);
        GetWindowRect(child,&pageBefore);
        SendMessageW(host,WM_COMMAND,MAKEWPARAM(608,BN_CLICKED),reinterpret_cast<LPARAM>(GetDlgItem(host,608)));
        Animate();
        GetWindowRect(GetDlgItem(host,601),&collapsed);
        GetWindowRect(child,&pageAfter);
        run.passed = run.passed && collapsed.right-collapsed.left < expanded.right-expanded.left &&
            pageAfter.left < pageBefore.left && IsWindowVisible(child);
        SendMessageW(host,WM_COMMAND,MAKEWPARAM(608,BN_CLICKED),reinterpret_cast<LPARAM>(GetDlgItem(host,608)));
        Animate();
        if (GetDlgItem(child,708)) run.passed=CheckDesktopPageBands(child) && run.passed;
        run.passed=CheckAppearanceGrid(child) && run.passed;
    }
    for (const auto id : {241,812,815,883,888})
        if (const auto edit=GetDlgItem(child,id)) run.passed=run.passed && Centered(edit);
    if (run.opened == 1) {
        for (const auto id : {241,815,883})
            if (const auto edit=GetDlgItem(child,id)) run.passed=run.passed && InputSizes(edit);
    }
    if (run.opened == 1 && GetDlgItem(child,819)) {
        wchar_t color[16]{};
        GetDlgItemTextW(child,812,color,16);
        run.passed = run.passed && lstrcmpW(color,L"#9CA6B8") == 0 && GetDlgItem(child,832);
    }
    if (!run.passed) std::cerr << "Actual page state " << child << " host-visible " << IsWindowVisible(host)
        << " child-visible " << IsWindowVisible(child) << " host-enabled " << IsWindowEnabled(host)
        << " opened " << run.opened << '\n';
    if (run.opened == 1 && GetDlgItem(child,894)) {
        RECT preset{}, slot{};
        GetWindowRect(GetDlgItem(child,881), &preset);
        GetWindowRect(GetDlgItem(child,882), &slot);
        run.passed = run.passed && preset.top == slot.top && preset.bottom == slot.bottom && preset.right < slot.left;
        SendDlgItemMessageW(child,881,CB_SETCURSEL,1,0);
        SendMessageW(child,WM_COMMAND,MAKEWPARAM(881,CBN_SELCHANGE),0);
        SendMessageW(child,WM_COMMAND,IDOK,0);
        run.passed = run.passed && themes::Current().preset == themes::Preset::Light;

        SetPropW(child,L"ColorPickerTest",&run);
        const auto timer = SetTimer(child, 3, 50, [](HWND owner, UINT, UINT_PTR id, DWORD) {
            HWND picker = nullptr;
            EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                if (!GetDlgItem(window, 943) || !IsWindowVisible(window)) return TRUE;
                *reinterpret_cast<HWND*>(data) = window;
                return FALSE;
            }, reinterpret_cast<LPARAM>(&picker));
            if (!picker) return;
            KillTimer(owner, id);
            auto& result = *static_cast<Run*>(GetPropW(owner,L"ColorPickerTest"));
            const auto bounds = [picker](int control) {
                RECT area{};
                GetWindowRect(GetDlgItem(picker, control), &area);
                return area;
            };
            const auto hex = bounds(943), confirm = bounds(IDOK), cancel = bounds(IDCANCEL);
            result.passed = result.passed && hex.bottom < confirm.top && confirm.right < cancel.left &&
                confirm.top == cancel.top && confirm.bottom == cancel.bottom;
            for (const auto& [tab, control] : {std::pair{901,910}, {902,922}, {903,930}}) {
                SendDlgItemMessageW(picker, tab, BM_CLICK, 0, 0);
                result.passed = result.passed && IsWindowVisible(GetDlgItem(picker,control)) &&
                    (IsWindowVisible(GetDlgItem(picker,923)) == (tab == 902));
            }
            SetDlgItemTextW(picker,943,L"#123456");
            SendDlgItemMessageW(picker, IDOK, BM_CLICK, 0, 0);
        });
        if (timer) SendDlgItemMessageW(child, 894, BM_CLICK, 0, 0);
        RemovePropW(child,L"ColorPickerTest");
        SendMessageW(child,WM_COMMAND,IDOK,0);
        run.passed = run.passed && timer && themes::Current().preset == themes::Preset::Custom &&
            themes::Current().colors.*themes::slots[0].member == RGB(0x12,0x34,0x56);
        if (!run.passed) std::cerr << "Theme picker layout or color application failed.\n";
    }
    if (run.opened == 1 && GetDlgItem(child,287)) {
        wchar_t summary[128]{};
        GetDlgItemTextW(child,287,summary,128);
        run.passed=run.passed && std::wstring_view(summary).find(L"Peek") != std::wstring_view::npos &&
            std::wstring_view(summary).find(L"Ctrl + Alt + 空格") != std::wstring_view::npos;
    }
    if (!run.passed || run.opened == 11) PostMessageW(host,WM_CLOSE,0,0);
    else {
        const auto navigation=GetDlgItem(host,601);
        SendMessageW(navigation,LB_SETCURSEL,run.opened % 10,0);
        PostMessageW(host,WM_COMMAND,MAKEWPARAM(601,LBN_SELCHANGE),reinterpret_cast<LPARAM>(navigation));
    }
}

INT_PTR CALLBACK Page(HWND window, UINT message, WPARAM, LPARAM parameter) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(window,DWLP_USER,parameter);
        SetTimer(window,1,100,nullptr);
        return TRUE;
    }
    auto* run = reinterpret_cast<Run*>(GetWindowLongPtrW(window,DWLP_USER));
    if (message == WM_TIMER && run) {
        KillTimer(window,1);
        // Do not show or raise either window here. Exercise the normal modal entry.
        CheckPage(run->host,*run);
        return TRUE;
    }
    return FALSE;
}
}

int main() {
    const RECT work{0, 0, 1920, 1040};
    const SIZE size{160, 48};
    const RECT top = pages::PlaceIndicator(work, size, 1, 0, 0);
    const RECT custom = pages::PlaceIndicator(work, size, 9, 0, 1000);
    if (top.left != (1920 - 160) / 2 || top.top != 24 || custom.left != 0 || custom.top != 1040 - 48) {
        std::cerr << "page indicator anchors are wrong\n";
        return 1;
    }
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_TAB_CLASSES};
    InitCommonControlsEx(&controls);
    const auto instance = GetModuleHandleW(nullptr);
    const auto file=std::filesystem::current_path()/(L"settings-ui-test-"+std::to_wstring(GetCurrentProcessId())+L".bin");
    peek::Binding binding;
    pages::Options pageOptions;
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        Run run;
        settings::Context context;
        context.open = [&](int,HWND host) {
            run.host = host;
            ++run.opened;
            if (attempt == 0 || attempt >= 4) {
                SetPropW(host,L"TestRun",&run);
                SetTimer(host,2,100,[](HWND host,UINT,UINT_PTR id,DWORD) {
                    KillTimer(host,id);
                    auto* run=static_cast<Run*>(GetPropW(host,L"TestRun"));
                    if (run) CheckPage(host,*run);
                });
                if (attempt == 0) {
                    pages::Editor editor{pageOptions,file};
                    editor.displays.push_back({nullptr,L"测试显示器"});
                    editor.current=[](HMONITOR) { return 0u; };
                    pages::Open(instance,host,editor);
                }
                else if (attempt == 4) appearance::Edit(instance,host,layout::DeskBoxAppearance());
                else if (attempt == 5) appearance::EditItems(instance,host,layout::DeskBoxAppearance());
                else if (attempt == 6) peek::EditShortcut(instance,host,binding,file);
                else themes::Edit(instance,host,file);
                return;
            }
            const auto result = ui::ShowDialog(instance,MAKEINTRESOURCEW(attempt == 3 ? 240 : 600),host,Page,reinterpret_cast<LPARAM>(&run));
            if (result == -1) {
                std::cerr << "The actual settings resource failed to open, Win32 error " << GetLastError() << '\n';
                run.passed=false;
                PostMessageW(host,WM_CLOSE,0,0);
            }
        };
        const auto result = settings::Open(instance,nullptr,std::move(context));
        if (result == -1 || !run.passed || run.opened != 11) {
            std::cerr << "Attempt " << attempt << " result " << result << " opened " << run.opened << '\n';
            std::cerr << "Settings must display its host and embedded page before processing page input.\n";
            return 1;
        }
    }
    std::filesystem::remove(file.parent_path()/(file.stem().native()+L"-ui-theme.bin"));
    themes::Load({});

    HWND settingsHost = nullptr;
    HWND settingsPage = nullptr;
    settings::Context exitContext;
    exitContext.open = [&](int, HWND host) {
        settingsHost = host;
        ui::ShowDialog(instance, MAKEINTRESOURCEW(240), host,
            [](HWND page, UINT message, WPARAM, LPARAM parameter) -> INT_PTR {
                if (message != WM_INITDIALOG) return FALSE;
                *reinterpret_cast<HWND*>(parameter) = page;
                SetTimer(page, 1, 20, [](HWND window, UINT, UINT_PTR timer, DWORD) {
                    KillTimer(window, timer);
                    ui::CloseDialogsForExit();
                });
                return TRUE;
            }, reinterpret_cast<LPARAM>(&settingsPage));
    };
    const auto exitResult = settings::Open(instance, nullptr, std::move(exitContext));
    if (exitResult != IDCANCEL || !settingsHost || !settingsPage ||
        IsWindow(settingsHost) || IsWindow(settingsPage)) {
        std::cerr << "Exiting must close both the settings host and its embedded modal page.\n";
        return 1;
    }
    return 0;
}
