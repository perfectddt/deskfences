#include "dialog_style.h"
#include "snapshots.h"
#include "ui_theme.h"
#include "snapshots_ids.h"
#include "desktop_placement.h"
#include "storage.h"
#include "wallpaper.h"
#include "text_match.h"
#include <dwmapi.h>
#include <map>

#include <algorithm>
#include <array>
#include <cwchar>
#include <fstream>
#include <set>
#include <vector>

namespace snapshots {
namespace {
constexpr std::wstring_view prefix = L"snapshot-";
constexpr std::size_t maxName = 64;

std::filesystem::path Directory(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-snapshots");
}

std::wstring Timestamp(bool milliseconds = false) {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::array<wchar_t, 32> text{};
    std::swprintf(text.data(), text.size(), L"%04u-%02u-%02u_%02u-%02u-%02u",
        static_cast<unsigned>(now.wYear), static_cast<unsigned>(now.wMonth),
        static_cast<unsigned>(now.wDay), static_cast<unsigned>(now.wHour),
        static_cast<unsigned>(now.wMinute), static_cast<unsigned>(now.wSecond));
    auto result = std::wstring(text.data());
    if (milliseconds) {
        result += L"-" + std::to_wstring(now.wMilliseconds);
    }
    return result;
}

struct Entry {
    std::wstring name;
    std::filesystem::path file;
    std::filesystem::file_time_type modified;
};

std::filesystem::path ImageFile(std::filesystem::path file) {
    return file.replace_extension(L".bmp");
}

std::optional<wallpaper::Image> CaptureDesktop(HWND owner) {
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width < 1 || height < 1) return std::nullopt;
    const double scale = std::min({1.0, 1600.0 / width, 1000.0 / height});
    wallpaper::Image image{std::max(1, static_cast<int>(width * scale)),
                           std::max(1, static_cast<int>(height * scale)), {}};
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height);
    const HWND root = owner ? GetAncestor(owner, GA_ROOT) : nullptr;
    const bool visible = root && IsWindowVisible(root);
    if (visible) ShowWindow(root, SW_HIDE);
    DwmFlush();
    const HDC screen = GetDC(nullptr);
    const HDC memory = screen ? CreateCompatibleDC(screen) : nullptr;
    const HBITMAP bitmap = memory ? CreateCompatibleBitmap(screen, image.width, image.height) : nullptr;
    const auto previous = bitmap ? SelectObject(memory, bitmap) : nullptr;
    const int mode = memory ? SetStretchBltMode(memory, HALFTONE) : 0;
    const bool captured = bitmap && StretchBlt(memory, 0, 0, image.width, image.height, screen, x, y, width, height, SRCCOPY);
    if (previous) SelectObject(memory, previous);
    BITMAPINFO dib{};
    dib.bmiHeader.biSize = sizeof(dib.bmiHeader);
    dib.bmiHeader.biWidth = image.width;
    dib.bmiHeader.biHeight = -image.height;
    dib.bmiHeader.biPlanes = 1;
    dib.bmiHeader.biBitCount = 32;
    const bool read = captured && GetDIBits(memory, bitmap, 0, image.height, image.pixels.data(), &dib, DIB_RGB_COLORS);
    if (mode) SetStretchBltMode(memory, mode);
    if (bitmap) DeleteObject(bitmap);
    if (memory) DeleteDC(memory);
    if (screen) ReleaseDC(nullptr, screen);
    if (visible) ShowWindow(root, SW_SHOWNOACTIVATE);
    if (!read) return std::nullopt;
    for (auto& pixel : image.pixels) pixel |= 0xff000000;
    return image;
}

bool SaveImage(const std::filesystem::path& file, const wallpaper::Image& image) {
    return storage::WriteAtomically(ImageFile(file), [&image](std::ostream& output) {
        BITMAPFILEHEADER header{};
        header.bfType = 0x4d42;
        header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER);
        header.bfSize = header.bfOffBits + static_cast<DWORD>(image.pixels.size() * sizeof(std::uint32_t));
        BITMAPINFOHEADER info{};
        info.biSize = sizeof(info);
        info.biWidth = image.width;
        info.biHeight = -image.height;
        info.biPlanes = 1;
        info.biBitCount = 32;
        output.write(reinterpret_cast<const char*>(&header), sizeof(header));
        output.write(reinterpret_cast<const char*>(&info), sizeof(info));
        output.write(reinterpret_cast<const char*>(image.pixels.data()), image.pixels.size() * sizeof(std::uint32_t));
    });
}

void PaintImage(HDC dc, const RECT& rect, const wallpaper::Image* image) {
    SetDCBrushColor(dc, themes::Colors().field);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (!image || image->pixels.empty()) {
        SetTextColor(dc, themes::Colors().muted);
        SetBkMode(dc, TRANSPARENT);
        auto label = rect;
        DrawTextW(dc, L"此快照暂无图片", -1, &label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    const auto fit = wallpaper::FitPreview(rect, *image);
    BITMAPINFO dib{};
    dib.bmiHeader.biSize = sizeof(dib.bmiHeader);
    dib.bmiHeader.biWidth = image->width;
    dib.bmiHeader.biHeight = -image->height;
    dib.bmiHeader.biPlanes = 1;
    dib.bmiHeader.biBitCount = 32;
    const int saved = SaveDC(dc);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc,0,0,nullptr);
    StretchDIBits(dc, fit.left,fit.top,fit.right-fit.left,fit.bottom-fit.top,0,0,image->width,image->height,
        image->pixels.data(),&dib,DIB_RGB_COLORS,SRCCOPY);
    RestoreDC(dc,saved);
}

std::vector<Entry> Entries(const std::filesystem::path& layoutFile) {
    std::error_code error;
    std::filesystem::directory_iterator file(Directory(layoutFile), error);
    const std::filesystem::directory_iterator end;
    std::vector<Entry> result;
    while (!error && file != end) {
        const auto stem = file->path().stem().native();
        if (file->path().extension() == L".bin" && stem.starts_with(prefix) &&
            stem.size() > prefix.size()) {
            std::error_code itemError;
            if (file->is_regular_file(itemError)) {
                const auto modified = file->last_write_time(itemError);
                result.push_back({stem.substr(prefix.size()), file->path(), modified});
            }
        }
        file.increment(error);
    }
    std::sort(result.begin(), result.end(), [](const Entry& left, const Entry& right) {
        return left.modified != right.modified ? left.modified > right.modified : left.name < right.name;
    });
    return result;
}

std::wstring Describe(const layout::State& state) {
    const auto topology = desktop::ReadTopology();
    std::size_t portals = 0;
    std::set<std::uint32_t> groups;
    for (const auto& fence : state) {
        portals += !fence.folder.empty();
        if (fence.tabGroup) groups.insert(fence.tabGroup);
    }
    std::wstring text = L"围栏 " + std::to_wstring(state.size()) +
        L" 个，门户 " + std::to_wstring(portals) + L" 个，标签组 " +
        std::to_wstring(groups.size()) + L" 个\r\n\r\n";
    for (std::size_t index = 0; index < state.size(); ++index) {
        const auto& fence = state[index];
        if (const auto* placement = desktop::FindPlacement(topology, fence.placements)) {
            const auto screen = std::find_if(topology.displays.begin(), topology.displays.end(),
                [placement](const auto& display) { return display.identity == placement->display; });
            text += screen != topology.displays.end() ? L"显示器 " + std::to_wstring(screen - topology.displays.begin() + 1)
                : L"未连接显示器 " + std::to_wstring(placement->display);
            text += L" · ";
        } else if (!fence.placements.empty()) {
            text += L"保存的屏幕 " + std::to_wstring(fence.placements.back().display) + L" · ";
        }
        text += L"第 " + std::to_wstring(fence.desktopPage + 1) + L" 页 · ";
        const auto label = fence.appearance.name.empty()
            ? (fence.folder.empty() ? L"围栏 " + std::to_wstring(index + 1) : L"门户")
            : fence.appearance.name;
        text += label + L" · " + (fence.folder.empty()
            ? std::to_wstring(fence.paths.size()) + L" 条引用" : fence.folder);
        if (fence.tabGroup) {
            text += L" · 标签组 " + std::to_wstring(fence.tabGroup);
            if (fence.activeTab) text += L"（选中）";
        }
        if (!fence.rule.extensions.empty() || !fence.rule.keyword.empty()) {
            text += L" · 自动规则";
        }
        text += L"\r\n";
    }
    return text;
}

struct Manager {
    const std::filesystem::path& layoutFile;
    const std::function<std::optional<layout::State>()>& capture;
    std::vector<Entry> files;
    std::optional<layout::State> selected;
    std::optional<layout::State> restore;
    std::map<std::filesystem::path, std::optional<wallpaper::Image>> thumbnails;
    std::optional<wallpaper::Image> image;
};

const Entry* Selection(HWND dialog, const Manager& manager) {
    const auto index = SendDlgItemMessageW(dialog, IDC_SNAPSHOT_LIST, LB_GETCURSEL, 0, 0);
    return index >= 0 && static_cast<std::size_t>(index) < manager.files.size()
        ? &manager.files[index] : nullptr;
}

void UpdatePreview(HWND dialog, Manager& manager) {
    const auto* entry = Selection(dialog, manager);
    manager.selected = entry ? layout::Load(entry->file) : std::nullopt;
    const auto preview = manager.selected ? Describe(*manager.selected)
        : (entry ? L"快照无法读取。" : L"请选择已保存的快照。");
    SetDlgItemTextW(dialog, IDC_SNAPSHOT_PREVIEW, preview.c_str());
    manager.image = entry ? wallpaper::Decode(ImageFile(entry->file), RGB(11,16,26),1600,1000) : std::nullopt;
    InvalidateRect(GetDlgItem(dialog,IDC_SNAPSHOT_IMAGE),nullptr,FALSE);
    if (entry) SetDlgItemTextW(dialog,IDC_SNAPSHOT_NAME,entry->name.c_str());
    EnableWindow(GetDlgItem(dialog, IDC_SNAPSHOT_RESTORE), manager.selected.has_value());
    EnableWindow(GetDlgItem(dialog, IDC_SNAPSHOT_DELETE), entry != nullptr);
    EnableWindow(GetDlgItem(dialog, IDC_SNAPSHOT_RENAME), entry != nullptr);
    EnableWindow(GetDlgItem(dialog, IDC_SNAPSHOT_OPEN), entry != nullptr);
}

void Refresh(HWND dialog, Manager& manager, const std::filesystem::path& select = {}) {
    auto entries = Entries(manager.layoutFile);
    std::array<wchar_t,128> query{};
    GetDlgItemTextW(dialog,IDC_SNAPSHOT_SEARCH,query.data(),query.size());
    manager.files.clear();
    for (auto& entry : entries) if (text::ContainsFolded(entry.name,query.data())) manager.files.push_back(std::move(entry));
    const HWND list = GetDlgItem(dialog, IDC_SNAPSHOT_LIST);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    LRESULT selected = 0;
    for (const auto& entry : manager.files) {
        const auto index = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.name.c_str()));
        if (index < 0) break;
        if (entry.file == select) selected = index;
    }
    SendMessageW(list, LB_SETCURSEL, selected, 0);
    UpdatePreview(dialog, manager);
}

constexpr std::size_t snapshotLimit = 30;

bool Digits(std::wstring_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](wchar_t ch) {
        return ch >= L'0' && ch <= L'9';
    });
}

bool DateText(std::wstring_view text) {
    return text.size() == 10 && text[4] == L'-' && text[7] == L'-' &&
        Digits(text.substr(0, 4)) && Digits(text.substr(5, 2)) && Digits(text.substr(8, 2));
}

bool ClockText(std::wstring_view text) {
    return text.size() == 8 && text[2] == L'-' && text[5] == L'-' &&
        Digits(text.substr(0, 2)) && Digits(text.substr(3, 2)) && Digits(text.substr(6, 2));
}

// Names the program fills in itself. Anything else was typed or renamed by the user.
bool GeneratedName(std::wstring_view name) {
    constexpr std::wstring_view daily = L"每日 ";
    constexpr std::wstring_view change = L"变动 ";
    constexpr std::wstring_view recovery = L"恢复前 ";
    if (name.size() == daily.size() + 10 && name.starts_with(daily) && DateText(name.substr(daily.size())))
        return true;
    if (name.size() == change.size() + 19 && name.starts_with(change) &&
        DateText(name.substr(change.size(), 10)) && name[change.size() + 10] == L' ' &&
        ClockText(name.substr(change.size() + 11)))
        return true;
    if (name.size() == 19 && name[10] == L'_' && DateText(name.substr(0, 10)) && ClockText(name.substr(11)))
        return true;
    if (!name.starts_with(recovery) || name.size() < recovery.size() + 21 || name[recovery.size() + 19] != L'-')
        return false;
    const auto body = name.substr(recovery.size());
    if (body[4] != L'-' || body[7] != L'-' || body[10] != L'_' || body[13] != L'-' || body[16] != L'-' ||
        !DateText(body.substr(0, 10)) || !ClockText(body.substr(11, 8)))
        return false;
    const auto extra = body.substr(20);
    const auto split = extra.find(L'-');
    return split == extra.npos ? Digits(extra)
        : split > 0 && Digits(extra.substr(0, split)) && Digits(extra.substr(split + 1));
}

std::filesystem::path KeepFile(std::filesystem::path file) {
    return file.replace_extension(L".keep");
}

bool PreferKeep(const std::filesystem::path& file) {
    std::error_code error;
    if (std::filesystem::exists(KeepFile(file), error) && !error) return true;
    auto stem = file.stem().native();
    if (stem.starts_with(prefix)) stem.erase(0, prefix.size());
    return !GeneratedName(stem);
}

void RemoveSnapshot(const std::filesystem::path& file) {
    std::error_code error;
    std::filesystem::remove(file, error);
    std::filesystem::remove(ImageFile(file), error);
    std::filesystem::remove(KeepFile(file), error);
}

// Keep thirty in total. Renamed snapshots, and any name the user chose, stay
// until the generated copies are gone. `spare` is the file just written.
void PruneSnapshots(const std::filesystem::path& layoutFile, const std::filesystem::path* spare = nullptr) {
    struct Item {
        std::filesystem::path file;
        std::filesystem::file_time_type modified{};
        bool named = false;
    };
    std::vector<Item> files;
    std::error_code error;
    for (std::filesystem::directory_iterator item(Directory(layoutFile), error), end;
         !error && item != end; item.increment(error)) {
        if (item->path().extension() != L".bin" || !item->path().stem().native().starts_with(prefix)) continue;
        std::error_code timeError;
        files.push_back({item->path(), item->last_write_time(timeError), PreferKeep(item->path())});
    }
    std::sort(files.begin(), files.end(), [](const Item& left, const Item& right) {
        if (left.named != right.named) return !left.named;
        return left.modified < right.modified;
    });
    for (std::size_t index = 0; files.size() > snapshotLimit && index < files.size();) {
        if (spare && files[index].file.filename() == spare->filename()) {
            ++index;
            continue;
        }
        RemoveSnapshot(files[index].file);
        files.erase(files.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void MarkRenamed(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::error_code error;
    const auto previous = KeepFile(from);
    const auto next = KeepFile(to);
    if (std::filesystem::exists(previous, error) && !error) std::filesystem::rename(previous, next, error);
    if (!std::filesystem::exists(next, error)) {
        std::ofstream created(next, std::ios::binary | std::ios::trunc);
    }
}

void SaveCurrent(HWND dialog, Manager& manager) {
    std::array<wchar_t, maxName + 1> name{};
    GetDlgItemTextW(dialog, IDC_SNAPSHOT_NAME, name.data(), static_cast<int>(name.size()));
    const auto file = FileForName(manager.layoutFile, name.data());
    if (!file) {
        SetDlgItemTextW(dialog, IDC_SNAPSHOT_STATUS, L"请输入有效的快照名称。");
        return;
    }
    std::error_code error;
    if (std::filesystem::exists(*file, error) &&
        MessageBoxW(dialog, L"覆盖同名快照？", L"布局快照", MB_YESNO | MB_DEFBUTTON2) != IDYES) {
        return;
    }
    const auto current = manager.capture();
    const auto picture = current ? CaptureDesktop(dialog) : std::nullopt;
    const bool saved = !error && current && layout::Save(*file, *current);
    const bool pictured = saved && picture && SaveImage(*file,*picture);
    SetDlgItemTextW(dialog, IDC_SNAPSHOT_STATUS, !saved ? L"保存失败，请检查存储位置。" :
        pictured ? L"已保存布局与屏幕图片。" : L"布局已保存，图片保存失败。");
    if (saved) {
        if (!pictured) std::filesystem::remove(ImageFile(*file),error);
        PruneSnapshots(manager.layoutFile, &*file);
        manager.thumbnails.erase(*file);
        SetDlgItemTextW(dialog,IDC_SNAPSHOT_SEARCH,L"");
        Refresh(dialog, manager, *file);
    }
}

void RenameSelected(HWND dialog, Manager& manager) {
    const auto* selected = Selection(dialog,manager);
    if (!selected) return;
    const auto original = selected->file;
    std::array<wchar_t,maxName+1> name{};
    GetDlgItemTextW(dialog,IDC_SNAPSHOT_NAME,name.data(),name.size());
    const auto target = FileForName(manager.layoutFile,name.data());
    if (!target || target == original) return;
    std::error_code error;
    if (std::filesystem::exists(*target,error) || error) {
        SetDlgItemTextW(dialog,IDC_SNAPSHOT_STATUS,L"名称已存在，请换一个名称。");
        return;
    }
    const auto image = ImageFile(original);
    const bool hasImage = std::filesystem::exists(image,error);
    if (error) return;
    if (hasImage) {
        std::filesystem::rename(image,ImageFile(*target),error);
        if (error) {
            SetDlgItemTextW(dialog,IDC_SNAPSHOT_STATUS,L"图片正在使用，无法重命名。");
            return;
        }
    }
    std::filesystem::rename(original,*target,error);
    if (error) {
        if (hasImage) {
            std::error_code rollback;
            std::filesystem::rename(ImageFile(*target),image,rollback);
        }
        SetDlgItemTextW(dialog,IDC_SNAPSHOT_STATUS,L"无法重命名快照。");
        return;
    }
    MarkRenamed(original, *target);
    manager.thumbnails.erase(original);
    SetDlgItemTextW(dialog,IDC_SNAPSHOT_SEARCH,L"");
    Refresh(dialog,manager,*target);
    SetDlgItemTextW(dialog,IDC_SNAPSHOT_STATUS,L"快照已重命名。");
}

struct Viewer {
    HWND manager;
    Manager& state;
    std::wstring name;
};

INT_PTR CALLBACK ViewerProc(HWND dialog,UINT message,WPARAM wParam,LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* viewer = reinterpret_cast<Viewer*>(lParam);
        SetWindowLongPtrW(dialog,DWLP_USER,lParam);
        SendDlgItemMessageW(dialog,IDC_SNAPSHOT_NAME,EM_SETLIMITTEXT,maxName,0);
        SetDlgItemTextW(dialog,IDC_SNAPSHOT_NAME,viewer->name.c_str());
        const auto* entry = Selection(viewer->manager,viewer->state);
        if (entry) {
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (GetFileAttributesExW(entry->file.c_str(),GetFileExInfoStandard,&data)) {
                FILETIME local{};
                SYSTEMTIME time{};
                std::array<wchar_t,64> date{}, clock{};
                if (FileTimeToLocalFileTime(&data.ftLastWriteTime,&local) && FileTimeToSystemTime(&local,&time)) {
                    GetDateFormatW(LOCALE_USER_DEFAULT,DATE_SHORTDATE,&time,nullptr,date.data(),date.size());
                    GetTimeFormatW(LOCALE_USER_DEFAULT,0,&time,nullptr,clock.data(),clock.size());
                    const auto label = std::wstring(L"拍摄日期  ") + date.data() + L"  " + clock.data();
                    SetDlgItemTextW(dialog,IDC_SNAPSHOT_STATUS,label.c_str());
                }
            }
        }
        return TRUE;
    }
    auto* viewer = reinterpret_cast<Viewer*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if (!viewer) return FALSE;
    if (message == WM_DRAWITEM && wParam == IDC_SNAPSHOT_IMAGE) {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        PaintImage(item.hDC,item.rcItem,viewer->state.image ? &*viewer->state.image : nullptr);
        return TRUE;
    }
    if (message == WM_COMMAND) {
        const auto command = LOWORD(wParam);
        if (command == IDC_SNAPSHOT_RENAME) {
            std::array<wchar_t,maxName+1> name{};
            GetDlgItemTextW(dialog,IDC_SNAPSHOT_NAME,name.data(),name.size());
            SetDlgItemTextW(viewer->manager,IDC_SNAPSHOT_NAME,name.data());
            RenameSelected(viewer->manager,viewer->state);
            if (const auto* entry = Selection(viewer->manager,viewer->state))
                SetDlgItemTextW(dialog,IDC_SNAPSHOT_NAME,entry->name.c_str());
            InvalidateRect(GetDlgItem(dialog,IDC_SNAPSHOT_IMAGE),nullptr,FALSE);
            return TRUE;
        }
        if (command == IDCANCEL || command == IDC_SNAPSHOT_RESTORE || command == IDC_SNAPSHOT_DELETE) {
            EndDialog(dialog,command);
            return TRUE;
        }
    }
    return FALSE;
}

void OpenViewer(HWND dialog,Manager& manager) {
    const auto* selected = Selection(dialog,manager);
    if (!selected) return;
    Viewer viewer{dialog,manager,selected->name};
    const auto action = ui::ShowDialog(reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(dialog,GWLP_HINSTANCE)),
        MAKEINTRESOURCEW(IDD_SNAPSHOT_VIEWER),dialog,ViewerProc,reinterpret_cast<LPARAM>(&viewer));
    if (action == IDC_SNAPSHOT_RESTORE || action == IDC_SNAPSHOT_DELETE) PostMessageW(dialog,WM_COMMAND,action,0);
}

INT_PTR CALLBACK ManagerProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* manager = reinterpret_cast<Manager*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(manager));
        SendDlgItemMessageW(dialog, IDC_SNAPSHOT_NAME, EM_SETLIMITTEXT, maxName, 0);
        SetDlgItemTextW(dialog, IDC_SNAPSHOT_NAME, Timestamp().c_str());
        const auto dpi = GetDpiForWindow(dialog);
        SendDlgItemMessageW(dialog,IDC_SNAPSHOT_LIST,LB_SETITEMHEIGHT,0,MulDiv(210,dpi,96));
        SendDlgItemMessageW(dialog,IDC_SNAPSHOT_LIST,LB_SETCOLUMNWIDTH,MulDiv(245,dpi,96),0);
        SendDlgItemMessageW(dialog,IDC_SNAPSHOT_SEARCH,EM_SETLIMITTEXT,120,0);
        const auto automation = LoadAutomation(manager->layoutFile);
        CheckDlgButton(dialog, IDC_SNAPSHOT_DAILY, automation.daily ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SNAPSHOT_CHANGE, automation.onChange ? BST_CHECKED : BST_UNCHECKED);
        PruneSnapshots(manager->layoutFile);
        Refresh(dialog, *manager);
        return TRUE;
    }
    auto* manager = reinterpret_cast<Manager*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_MEASUREITEM) {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (item && item->CtlID == IDC_SNAPSHOT_LIST) {
            item->itemHeight=MulDiv(210,GetDpiForWindow(dialog),96);
            return TRUE;
        }
    }
    if (!manager) return FALSE;
    if (message == WM_DRAWITEM) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (item.CtlID == IDC_SNAPSHOT_IMAGE) {
            PaintImage(item.hDC,item.rcItem,manager->image ? &*manager->image : nullptr);
            return TRUE;
        }
        if (item.CtlID == IDC_SNAPSHOT_LIST && item.itemID < manager->files.size()) {
            const auto& entry=manager->files[item.itemID];
            auto cached=manager->thumbnails.find(entry.file);
            if (cached == manager->thumbnails.end()) {
                if (manager->thumbnails.size() >= 12) manager->thumbnails.clear();
                cached=manager->thumbnails.emplace(entry.file,wallpaper::Decode(ImageFile(entry.file),RGB(11,16,26),300,180)).first;
            }
            const auto old=SaveDC(item.hDC);
            SetDCBrushColor(item.hDC,(item.itemState & ODS_SELECTED) ? themes::Colors().selection : themes::Colors().card);
            FillRect(item.hDC,&item.rcItem,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            auto photo=item.rcItem;
            InflateRect(&photo,-8,-8);
            photo.bottom-=30;
            PaintImage(item.hDC,photo,cached->second ? &*cached->second : nullptr);
            RECT label{photo.left,photo.bottom+4,photo.right,item.rcItem.bottom-5};
            SetTextColor(item.hDC,themes::Colors().ink);
            SetBkMode(item.hDC,TRANSPARENT);
            const auto font=SendMessageW(dialog,WM_GETFONT,0,0);
            if(font) SelectObject(item.hDC,reinterpret_cast<HFONT>(font));
            DrawTextW(item.hDC,entry.name.c_str(),-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            RestoreDC(item.hDC,old);
            return TRUE;
        }
    }
    if (message != WM_COMMAND) return FALSE;
    switch (LOWORD(wParam)) {
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case IDC_SNAPSHOT_LIST:
        if (HIWORD(wParam) == LBN_SELCHANGE) UpdatePreview(dialog, *manager);
        if (HIWORD(wParam) == LBN_DBLCLK) OpenViewer(dialog,*manager);
        return TRUE;
    case IDC_SNAPSHOT_IMAGE:
        if (HIWORD(wParam) == STN_CLICKED) OpenViewer(dialog,*manager);
        return TRUE;
    case IDC_SNAPSHOT_OPEN: OpenViewer(dialog,*manager); return TRUE;
    case IDC_SNAPSHOT_SEARCH:
        if (HIWORD(wParam) == EN_CHANGE) Refresh(dialog,*manager);
        return TRUE;
    case IDC_SNAPSHOT_RENAME: RenameSelected(dialog,*manager); return TRUE;
    case IDC_SNAPSHOT_SAVE:
        SaveCurrent(dialog, *manager);
        return TRUE;
    case IDC_SNAPSHOT_DAILY:
    case IDC_SNAPSHOT_CHANGE: {
        auto automation = LoadAutomation(manager->layoutFile);
        if (LOWORD(wParam) == IDC_SNAPSHOT_DAILY)
            automation.daily = IsDlgButtonChecked(dialog, IDC_SNAPSHOT_DAILY) == BST_CHECKED;
        else automation.onChange = IsDlgButtonChecked(dialog, IDC_SNAPSHOT_CHANGE) == BST_CHECKED;
        SetDlgItemTextW(dialog, IDC_SNAPSHOT_STATUS, SaveAutomation(manager->layoutFile, automation)
            ? L"已保存自动快照设置。" : L"无法保存自动快照设置。");
        return TRUE;
    }
    case IDC_SNAPSHOT_RESTORE:
        if (manager->selected && MessageBoxW(dialog,
                L"恢复这份布局？当前布局会另存为恢复前快照。",
                L"布局快照", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            manager->restore = std::move(manager->selected);
            EndDialog(dialog, IDOK);
        }
        return TRUE;
    case IDC_SNAPSHOT_DELETE:
        if (const auto* entry = Selection(dialog, *manager); entry &&
            MessageBoxW(dialog, L"删除所选快照？当前布局会保留。", L"布局快照",
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            std::error_code error;
            const bool removed = std::filesystem::remove(entry->file, error);
            if (removed) {
                std::filesystem::remove(ImageFile(entry->file),error);
                std::filesystem::remove(KeepFile(entry->file),error);
                manager->thumbnails.erase(entry->file);
            }
            SetDlgItemTextW(dialog, IDC_SNAPSHOT_STATUS, removed ? L"已删除快照。" : L"无法删除快照。");
            Refresh(dialog, *manager);
        }
        return TRUE;
    default:
        return FALSE;
    }
}
}

std::optional<std::filesystem::path> FileForName(const std::filesystem::path& layoutFile,
                                                std::wstring_view name) {
    if (layoutFile.empty() || name.empty() || name.size() > maxName ||
        name.front() == L' ' || name.back() == L' ' || name.back() == L'.' ||
        name.find_first_of(L"<>:\"/\\|?*") != name.npos ||
        std::any_of(name.begin(), name.end(), [](wchar_t ch) { return ch < 32; })) {
        return std::nullopt;
    }
    return Directory(layoutFile) / (std::wstring(prefix) + std::wstring(name) + L".bin");
}

// Manual saves store a screen copy beside the layout. Recovery and automatic saves
// have to do the same, or the manager has nothing to draw.
void RememberPicture(const std::filesystem::path& file) {
    std::error_code error;
    if (const auto picture = CaptureDesktop(nullptr)) {
        if (!SaveImage(file, *picture)) std::filesystem::remove(ImageFile(file), error);
    }
}

bool SaveRecovery(const std::filesystem::path& layoutFile, const layout::State& state) {
    const auto label = L"恢复前 " + Timestamp(true);
    for (unsigned attempt = 0; attempt < 10; ++attempt) {
        const auto file = FileForName(layoutFile, attempt ? label + L"-" + std::to_wstring(attempt) : label);
        std::error_code error;
        if (!file) return false;
        if (!std::filesystem::exists(*file, error)) {
            if (error || !layout::Save(*file, state)) return false;
            RememberPicture(*file);
            PruneSnapshots(layoutFile, &*file);
            return true;
        }
    }
    return false;
}

namespace {
std::filesystem::path AutomationFile(const std::filesystem::path& layoutFile) {
    return layoutFile.parent_path() / (layoutFile.stem().native() + L"-snapshot-auto.txt");
}

}

Automation LoadAutomation(const std::filesystem::path& layoutFile) {
    Automation result;
    std::ifstream input(AutomationFile(layoutFile));
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "daily=1") result.daily = true;
        else if (line == "daily=0") result.daily = false;
        else if (line == "change=1") result.onChange = true;
        else if (line == "change=0") result.onChange = false;
    }
    return result;
}

bool SaveAutomation(const std::filesystem::path& layoutFile, const Automation& automation) {
    if (layoutFile.empty()) return false;
    std::ofstream output(AutomationFile(layoutFile), std::ios::binary | std::ios::trunc);
    output << (automation.daily ? "daily=1\n" : "daily=0\n")
           << (automation.onChange ? "change=1\n" : "change=0\n");
    return static_cast<bool>(output);
}

bool SaveAutomatic(const std::filesystem::path& layoutFile, const layout::State& state, std::wstring_view name) {
    const auto file = FileForName(layoutFile, name);
    if (!file) return false;
    std::error_code error;
    if (std::filesystem::exists(*file, error)) {
        if (!error) PruneSnapshots(layoutFile);
        return !error;
    }
    if (!layout::Save(*file, state)) return false;
    RememberPicture(*file);
    PruneSnapshots(layoutFile, &*file);
    return true;
}

std::optional<layout::State> OpenManager(HINSTANCE instance, HWND owner,
                                        const std::filesystem::path& layoutFile,
                                        const std::function<std::optional<layout::State>()>& capture) {
    Manager manager{layoutFile, capture, {}, {}, {}, {}, {}};
    ui::ShowDialog(instance, MAKEINTRESOURCEW(IDD_SNAPSHOTS), owner, ManagerProc,
                    reinterpret_cast<LPARAM>(&manager));
    return std::move(manager.restore);
}
}
