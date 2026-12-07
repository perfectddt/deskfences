#include "dialog_style.h"
#include "plugins.h"
#include "plugin_store.h"
#include "todo_plugin_api.h"
#include "todo_tasks.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <psapi.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace desktop {
// This test never opens a search result; keep shell execution out of the UI harness.
bool OpenReference(HWND, const std::wstring&) { return false; }
}

namespace {
struct Memory {
    std::size_t working = 0;
    std::size_t privateBytes = 0;
};

Memory ProcessMemory() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
    return {counters.WorkingSetSize, counters.PrivateUsage};
}

void Expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void Write(const std::filesystem::path& file, const std::string& text) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!output) throw std::runtime_error("write test org");
}

std::string Read(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

std::wstring Text(HWND window) {
    const int length = GetWindowTextLengthW(window);
    std::wstring result(static_cast<std::size_t>(length) + 1, L'\0');
    const auto written = GetWindowTextW(window, result.data(), length + 1);
    result.resize(std::max(0, written));
    return result;
}

std::wstring Text(HWND dialog, int id) {
    return Text(GetDlgItem(dialog, id));
}

void Pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

std::filesystem::path shots;
void Snapshot(HWND window, const wchar_t* name) {
    if (shots.empty() || !window) return;
    if (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) window = GetAncestor(window, GA_ROOT);
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Pump();
    Sleep(100);
    Pump();
    RECT bounds{};
    DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds));
    if (bounds.right <= bounds.left) GetWindowRect(window, &bounds);
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    const auto screen = GetDC(nullptr);
    const auto dc = CreateCompatibleDC(screen);
    const auto bitmap = CreateCompatibleBitmap(screen, width, height);
    const auto previous = SelectObject(dc, bitmap);
    BitBlt(dc, 0, 0, width, height, screen, bounds.left, bounds.top, SRCCOPY);
    SelectObject(dc, previous);
    ReleaseDC(nullptr, screen);
    BITMAP info{};
    GetObjectW(bitmap, sizeof(info), &info);
    std::vector<unsigned char> pixels(static_cast<std::size_t>(info.bmWidthBytes) * info.bmHeight);
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = info.bmWidth;
    header.biHeight = info.bmHeight;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    GetDIBits(dc, bitmap, 0, info.bmHeight, pixels.data(), reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS);
    DeleteDC(dc);
    BITMAPFILEHEADER file{};
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(file) + sizeof(header);
    file.bfSize = static_cast<DWORD>(file.bfOffBits + pixels.size());
    std::ofstream output(shots / (std::wstring(name) + L".bmp"), std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(&file), sizeof(file));
    output.write(reinterpret_cast<const char*>(&header), sizeof(header));
    output.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    DeleteObject(bitmap);
}

struct DialogAction {
    std::function<void(HWND)> run;
    bool seen = false;
    unsigned checks = 0;
    std::exception_ptr error;
    std::filesystem::path logFolder;
};
DialogAction* action = nullptr;

HWND FindDialog() {
    HWND found = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
        wchar_t type[16]{};
        GetClassNameW(window, type, static_cast<int>(std::size(type)));
        if (lstrcmpW(type, L"#32770") || !IsWindowVisible(window) || !GetDlgItem(window, IDOK)) return TRUE;
        *reinterpret_cast<HWND*>(data) = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

void CALLBACK HandleDialog(HWND, UINT, UINT_PTR timer, DWORD) {
    const auto dialog = FindDialog();
    if (!dialog) {
        if (++action->checks < 100) return;
        if (const auto window = GetForegroundWindow()) {
            SendMessageW(window, WM_COMMAND, IDCANCEL, 0);
            EndDialog(window, IDCANCEL);
        }
        action->checks = 0;
        return;
    }
    action->seen = true;
    KillTimer(nullptr, timer);
    try {
        action->run(dialog);
    } catch (...) {
        std::ofstream log(action->logFolder / L"dialog-error.txt");
        const auto title = Text(dialog);
        const auto scheduled = Text(dialog, 4201);
        log << "title-bytes=" << title.size() << " scheduled-bytes=" << scheduled.size() << "\n";
        for (const auto c : title) log << static_cast<unsigned>(c) << ' ';
        log << "\n";
        for (const auto c : scheduled) log << static_cast<unsigned>(c) << ' ';
        log << "\n";
        for (HWND child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            log << "child=" << GetDlgCtrlID(child) << " length=" << GetWindowTextLengthW(child) << "\n";
        }
        action->error = std::current_exception();
        if (IsWindow(dialog)) EndDialog(dialog, IDCANCEL);
    }
}

HWND FindAnyDialog() {
    HWND found = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
        wchar_t type[16]{};
        GetClassNameW(window, type, static_cast<int>(std::size(type)));
        if (lstrcmpW(type, L"#32770") || !IsWindowVisible(window)) return TRUE;
        *reinterpret_cast<HWND*>(data) = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

void CALLBACK HandlePrompt(HWND, UINT, UINT_PTR timer, DWORD) {
    const auto dialog = FindAnyDialog();
    if (!dialog) {
        if (++action->checks < 100) return;
        if (const auto window = GetForegroundWindow()) SendMessageW(window, WM_COMMAND, IDCANCEL, 0);
        action->checks = 0;
        return;
    }
    action->seen = true;
    KillTimer(nullptr, timer);
    try {
        action->run(dialog);
    } catch (...) {
        action->error = std::current_exception();
        if (IsWindow(dialog)) EndDialog(dialog, IDCANCEL);
    }
}

template<typename Invoke>
void WithPrompt(Invoke invoke, std::function<void(HWND)> run) {
    DialogAction next{std::move(run), false, 0, nullptr, shots.empty() ? std::filesystem::current_path() : shots};
    action = &next;
    const auto timer = SetTimer(nullptr, 0, 50, HandlePrompt);
    Expect(timer != 0, "dialog timer");
    invoke();
    KillTimer(nullptr, timer);
    action = nullptr;
    if (next.error) std::rethrow_exception(next.error);
    Expect(next.seen, "dialog was created and handled");
}

template<typename Invoke>
void WithDialog(Invoke invoke, std::function<void(HWND)> run) {
DialogAction next{std::move(run), false, 0, nullptr, shots.empty() ? std::filesystem::current_path() : shots};
    action = &next;
    const auto timer = SetTimer(nullptr, 0, 50, HandleDialog);
    Expect(timer != 0, "dialog timer");
    invoke();
    KillTimer(nullptr, timer);
    action = nullptr;
    if (next.error) std::rethrow_exception(next.error);
    Expect(next.seen, "dialog was created and handled");
}

constexpr int viewWidth = 560;
constexpr int viewHeight = 440;
int RowY(int visual) {
    return 76 + visual * 34 + 17;
}

void DoubleClick(HWND view, int row = 0) {
    SendMessageW(view, WM_LBUTTONDBLCLK, 0, MAKELPARAM(100, RowY(row)));
}

void Swipe(HWND view, int row = 0) {
    SendMessageW(view, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(250, RowY(row)));
    Pump();
    SendMessageW(view, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(150, RowY(row)));
    Pump();
    SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(150, RowY(row)));
    Pump();
}

void SwipeAction(HWND view, int index) {
    Swipe(view);
    const int x = 6 + static_cast<int>((viewWidth - 12) * (index * 2 + 1) / 8);
    SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(x, RowY(0)));
    SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(x, RowY(0)));
}
}

int main(int argc, char** argv) {
    const auto folder = std::filesystem::current_path() /
        (L"todo-plugin-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const auto org = folder / L"org";
    const auto layout = folder / L"layout.bin";
    HWND parent = nullptr;
    const auto cleanup = [&] {
        if (parent) DestroyWindow(parent);
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    };
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--shots") shots = argv[2];
        else Expect(argc == 1, "usage: todo-plugin-test [--shots directory]");
        if (!shots.empty()) std::filesystem::create_directories(shots);
        std::filesystem::create_directories(org);
        std::string first = "* TODO [#A] QA needle 编辑任务 :工作:\r\n"
            "SCHEDULED: <2026-12-01>\r\nDEADLINE: <2026-12-03>\r\n"
            ":PROPERTIES:\r\n:ID: keep-id\r\n:END:\r\nQA body sentinel\r\n";
        for (int file = 0; file < 205; ++file) {
            char name[32]{};
            sprintf_s(name, "file%03d.org", file);
            if (file == 0) {
                Write(org / name, first + "** NEXT 子任务\r\n- [ ] QA checkbox\r\n");
            } else {
                char body[256]{};
                sprintf_s(body, "* TODO Task %03d A :work:\r\n* NEXT Task %03d B\r\n", file, file);
                Write(org / name, body);
            }
        }
        Write(org / L"target.org", "* TODO Existing target\r\n");
        const auto loaded = orgtasks::ReadFolder(org, {});
        Expect(loaded.items.size() == 412 && !loaded.limited, "read more than 200 files and 300 items");

        plugins::Store store(layout);
        todo::Settings settings;
        settings.orgFolder = org;
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "save disabled test settings");
        Expect(!plugins::TodoPluginAvailable(layout), "disabled todo plugin is unavailable");
        settings.enabled = true;
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "save enabled test settings");
        Expect(plugins::TodoPluginAvailable(layout), "enabled todo plugin is available");
        const auto installed = store.Installed();
        Expect(installed.empty(), "no bundled plugins appear in a fresh store");

        INITCOMMONCONTROLSEX common{sizeof(common), ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&common);
        WNDCLASSW hostClass{};
        hostClass.lpfnWndProc = DefWindowProcW;
        hostClass.hInstance = GetModuleHandleW(nullptr);
        hostClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        hostClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        hostClass.lpszClassName = L"DeskFencesTodoPluginTest";
        Expect(RegisterClassW(&hostClass) != 0, "register test host");
        parent = CreateWindowExW(WS_EX_TOOLWINDOW, hostClass.lpszClassName, L"待办插件测试",
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 30, 30, 600, 520, nullptr, nullptr,
            hostClass.hInstance, nullptr);
        Expect(parent != nullptr, "create test host");

        wchar_t moduleFile[MAX_PATH]{};
        Expect(GetModuleFileNameW(nullptr, moduleFile, MAX_PATH) != 0, "locate test executable");
        const auto modulePath = std::filesystem::path(moduleFile).parent_path() / L"DeskFences.Todo.dll";
        const auto module = LoadLibraryW(modulePath.c_str());
        Expect(module != nullptr, "load built todo plugin");
        using Load = const DeskFencesTodoPlugin* (*)();
        const auto raw = GetProcAddress(module, "DeskFencesTodoLoad");
        Load loadPlugin = nullptr;
        std::memcpy(&loadPlugin, &raw, sizeof(loadPlugin));
        const auto* plugin = loadPlugin ? loadPlugin() : nullptr;
        Expect(plugin && plugin->api == deskFencesTodoApi && plugin->create, "plugin ABI");

        std::wstring status;
        unsigned changed = 0;
        DeskFencesTodoHost host{};
        host.api = deskFencesTodoApi;
        host.fence = parent;
        host.parent = parent;
        host.context = &status;
        host.body = RGB(34, 41, 54);
        host.ink = RGB(235, 238, 244);
        host.accent = RGB(100, 170, 235);
        host.font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        host.dpi = 96;
        host.layoutFile = layout.c_str();
        host.status = [](void* context, const wchar_t* text) {
            *static_cast<std::wstring*>(context) = text ? text : L"";
        };
        host.changed = [](void*) {};
        host.dialog = [](void*, HINSTANCE instance, const DLGTEMPLATE* resource,
                         HWND owner, DLGPROC procedure, LPARAM data) {
            return ui::ShowDialogTemplate(instance, resource, owner, procedure, data);
        };
        const auto before = ProcessMemory();
        const auto view = plugin->create(&host, 0, 0, viewWidth, viewHeight);
        Expect(view != nullptr, "create plugin view");
        const auto after = ProcessMemory();
        ShowWindow(parent, SW_SHOW);
        UpdateWindow(parent);
        Expect((GetClassLongPtrW(view, GCL_STYLE) & CS_DBLCLKS) != 0, "plugin accepts native double clicks");
        const auto draft = GetDlgItem(view, 11);
        const auto clear = GetDlgItem(view, 12);
        Expect(draft && clear && !IsWindowVisible(clear), "org filter replaces local add and clear controls");
        const auto dc = CreateCompatibleDC(nullptr);
        const auto brush = SendMessageW(view, WM_CTLCOLOREDIT, reinterpret_cast<WPARAM>(dc), reinterpret_cast<LPARAM>(draft));
        Expect(brush != 0 && GetTextColor(dc) == host.ink && GetDCBrushColor(dc) == RGB(52, 63, 82),
               "filter uses the dark theme colors");
        DeleteDC(dc);
        Snapshot(parent, L"01-dark-filter");

        SetWindowTextW(draft, L"title:needle");
        Pump();
        WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
            Expect(Text(dialog) == L"可视化编辑条目", "dynamic dialog title is aligned");
            Expect(Text(dialog, 4102) == L"QA needle 编辑任务", "double click opens the selected Org item");
            Snapshot(dialog, L"02-visual-editor");
            SetDlgItemTextW(dialog, 4102, L"QA needle 已编辑");
            SetDlgItemTextW(dialog, 4108, L"工作, 测试");
            SendDlgItemMessageW(dialog, 4107, CB_SETCURSEL, 2, 0);
            SetDlgItemTextW(dialog, 4110, L"2026-02-31");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
            Expect(IsWindow(dialog) && Text(dialog, 4113).find(L"日期") != std::wstring::npos,
                   "visual editor rejects invalid dates");
            SetDlgItemTextW(dialog, 4110, L"2026-12-02");
            SetDlgItemTextW(dialog, 4112, L"2026-12-04");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        auto source = Read(org / L"file000.org");
        Expect(source.find("QA needle ") != std::string::npos && source.find("[#B]") != std::string::npos &&
               source.find(":ID: keep-id") != std::string::npos && source.find("QA body sentinel") != std::string::npos &&
               source.find(":测试:") != std::string::npos, "visual editor writes fields and preserves body and properties");

        Swipe(view);
        Snapshot(parent, L"03-swipe-actions");
        WithDialog([&] { SwipeAction(view, 2); }, [&](HWND dialog) {
            Expect(Text(dialog) == L"设置计划与截止日期" && Text(dialog, 4201) == L"2026-12-02",
                   "swipe date action opens dates");
            SetDlgItemTextW(dialog, 4202, L"2026-02-31");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
            Expect(IsWindow(dialog) && !Text(dialog, 4203).empty(), "date window rejects impossible dates");
            SetDlgItemTextW(dialog, 4202, L"2026-12-05");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        source = Read(org / L"file000.org");
        Expect(source.find("DEADLINE: <2026-12-05>") != std::string::npos, "date action writes back");

        WithDialog([&] { SwipeAction(view, 1); }, [&](HWND dialog) {
            Expect(Text(dialog) == L"移动 Org 条目", "swipe move action opens target picker");
            const auto count = SendDlgItemMessageW(dialog, 4102, CB_GETCOUNT, 0, 0);
            Expect(count == 205, "move picker lists every other Org file");
            Snapshot(dialog, L"04-move-dialog");
            int target = -1;
            for (int index = 0; index < count; ++index) {
                wchar_t label[MAX_PATH]{};
                SendDlgItemMessageW(dialog, 4102, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(label));
                if (lstrcmpW(label, L"target.org") == 0) target = index;
            }
            Expect(target >= 0, "move target is available");
            SendDlgItemMessageW(dialog, 4102, CB_SETCURSEL, target, 0);
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        source = Read(org / L"file000.org");
        const auto target = Read(org / L"target.org");
        Expect(source.find("QA needle") == std::string::npos && target.find("QA needle") != std::string::npos &&
               target.find("QA body sentinel") != std::string::npos && target.find("QA 子任务") == std::string::npos,
               "move transfers the complete subtree");

        WithPrompt([&] { SwipeAction(view, 3); }, [&](HWND dialog) {
            Expect(Text(dialog).find(L"删除待办") != std::wstring::npos, "delete asks for confirmation");
            Snapshot(dialog, L"05-delete-confirmation");
            SendMessageW(dialog, WM_COMMAND, IDNO, 0);
        });
        Expect(Read(org / L"target.org").find("QA needle") != std::string::npos, "cancel keeps the Org item");

        SetWindowTextW(draft, L"");
        for (int index = 0; index < 500; ++index) SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
        Pump();
        WithDialog([&] { DoubleClick(view, 4); }, [&](HWND dialog) {
            Expect(Text(dialog, 4102) == L"Task 204 A", "scroll reaches items beyond the old 300 item cap");
            SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        });
        for (int index = 0; index < 500; ++index) SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
        SetWindowTextW(draft, L"title:needle");
        const auto filtered = ProcessMemory();
        std::cout << "items=412 files=206 working-set=" << after.working / 1024
                  << " KiB private=" << after.privateBytes / 1024 << " KiB loaded-delta="
                  << static_cast<long long>(after.privateBytes) - static_cast<long long>(before.privateBytes)
                  << " bytes filtered-private=" << filtered.privateBytes / 1024 << " KiB\n";
        plugin->destroy(view);
        FreeLibrary(module);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        cleanup();
        return 1;
    }
    cleanup();
}
