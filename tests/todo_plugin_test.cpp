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

HWND FindMenuWindow() {
    HWND found = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
        wchar_t type[16]{};
        GetClassNameW(window, type, static_cast<int>(std::size(type)));
        if (lstrcmpW(type, L"#32768") || !IsWindowVisible(window)) return TRUE;
        *reinterpret_cast<HWND*>(data) = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

void CALLBACK HandleMenu(HWND, UINT, UINT_PTR timer, DWORD) {
    const auto menu = FindMenuWindow();
    if (!menu) {
        if (++action->checks < 100) return;
        action->checks = 0;
        return;
    }
    action->seen = true;
    KillTimer(nullptr, timer);
    try {
        action->run(menu);
    } catch (...) {
        action->error = std::current_exception();
        PostMessageW(menu, WM_KEYDOWN, VK_ESCAPE, 0);
    }
}

template<typename Invoke>
void WithMenu(Invoke invoke, std::function<void(HWND)> run) {
    DialogAction next{std::move(run), false, 0, nullptr, shots.empty() ? std::filesystem::current_path() : shots};
    action = &next;
    const auto timer = SetTimer(nullptr, 0, 50, HandleMenu);
    Expect(timer != 0, "menu timer");
    invoke();
    KillTimer(nullptr, timer);
    action = nullptr;
    if (next.error) std::rethrow_exception(next.error);
    Expect(next.seen, "saved-filter menu was opened");
}

constexpr int viewWidth = 560;
constexpr int viewHeight = 474;
int RowY(int visual) {
    return 110 + visual * 34 + 17;
}

void DoubleClick(HWND view, int row = 0) {
    SendMessageW(view, WM_LBUTTONDBLCLK, 0, MAKELPARAM(180, RowY(row)));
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
    // The revealed actions sit at the right, just left of the 22px chevron.
    const int x = viewWidth - 6 - 22 - 3 - (3 - index) * 43 - 20;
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
        settings.filter = L"title:needle";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "save disabled test settings");
        Expect(!plugins::TodoPluginAvailable(layout), "disabled todo plugin is unavailable");
        settings.enabled = true;
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "save enabled test settings");
        Expect(!plugins::TodoPluginAvailable(layout), "settings alone do not install the todo plugin");
        Expect(store.SetEnabled("todo", true), "enable marker alone is not an installation");
        Expect(!plugins::TodoPluginAvailable(layout), "a missing module stays unavailable");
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
        Expect(plugins::InstallTodoModule(layout, modulePath), "install the todo plugin");
        Expect(plugins::TodoPluginAvailable(layout), "enabled todo plugin is available");
        const auto module = LoadLibraryW(plugins::TodoModulePath(layout).c_str());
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

        // An Emacs file is LF. The editor shows the headline inside the body box. Each 写回
        // must replace that one entry. This is the "第七魔女" report: every save added a copy.
        Write(org / L"echo.org",
            "* TODO \xe7\xac\xac\xe4\xb8\x83\xe9\xad\x94\xe5\xa5\xb3\xef\xbc\x9a\xe6\x88\x91\xe7\x9a\x84\xe9\xad\x94\xe6\xb3\x95\xe6\xb2\xa1\xe6\x9c\x89\xe4\xb8\x8a\xe9\x99\x90\n"
            "[[file:mainImage/deskfences-0.9.4-colors.png]]\n");
        settings.filter = L"file:echo.org";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "filter the echoed headline");
        plugin->reload(view);
        auto countTodo = [](const std::string& bytes) {
            int count = 0;
            for (std::size_t at = 0; (at = bytes.find("* TODO", at)) != std::string::npos; at += 6) ++count;
            return count;
        };
        for (int pass = 0; pass < 3; ++pass) {
            WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
                const auto body = Text(dialog, 4115);
                Expect(body.find(L"* TODO") != std::wstring::npos, "the body box still shows the headline being saved");
                SendMessageW(dialog, WM_COMMAND, IDOK, 0);
            });
            const auto saved = Read(org / L"echo.org");
            if (countTodo(saved) != 1) {
                std::cerr << "echo pass " << pass << " bytes: " << saved << "\n";
                throw std::runtime_error("saving the open editor added another headline");
            }
        }
        WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
            SetDlgItemTextW(dialog, 4115, L"* TODO 第七魔女：我的魔法没有上限");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        const auto dropped = Read(org / L"echo.org");
        if (countTodo(dropped) != 1 || dropped.find("[[file:") != std::string::npos) {
            std::cerr << "echo dropped bytes: " << dropped << "\n";
            throw std::runtime_error("deleting the picture line left an extra headline");
        }
        // One click can deliver IDOK twice (the button and the dialog default). The second
        // must not write the entry again after the list has been reloaded.
        WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
            const auto button = GetDlgItem(dialog, IDOK);
            SendMessageW(button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(4, 4));
            SendMessageW(button, WM_LBUTTONUP, 0, MAKELPARAM(4, 4));
            Pump();
            if (IsWindow(dialog)) SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        const auto clicked = Read(org / L"echo.org");
        if (countTodo(clicked) != 1) {
            std::cerr << "echo click bytes: " << clicked << "\n";
            throw std::runtime_error("one click of 写回 wrote the headline more than once");
        }
        // Deleting a picture asks with MessageBoxW while the editor is still open. That box
        // pumps messages. A queued 写回 must not land in the middle of the confirm, and one
        // accepted delete followed by one 写回 must still leave a single headline.
        Write(org / L"echo.org",
            "* TODO \xe7\xac\xac\xe4\xb8\x83\xe9\xad\x94\xe5\xa5\xb3\xef\xbc\x9a\xe6\x88\x91\xe7\x9a\x84\xe9\xad\x94\xe6\xb3\x95\xe6\xb2\xa1\xe6\x9c\x89\xe4\xb8\x8a\xe9\x99\x90\n"
            "[[file:mainImage/deskfences-0.9.4-colors.png]]\n");
        plugin->reload(view);
        WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
            WithPrompt([&] {
                PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
                SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(4300, 2), 0);
            }, [&](HWND prompt) {
                SendMessageW(prompt, WM_COMMAND, IDOK, 0);
            });
            if (IsWindow(dialog)) SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        const auto confirmed = Read(org / L"echo.org");
        if (countTodo(confirmed) != 1) {
            std::cerr << "echo confirm bytes: " << confirmed << "\n";
            throw std::runtime_error("confirming the picture delete wrote the headline twice");
        }
        settings.filter = L"title:needle";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "restore the needle filter");
        plugin->reload(view);
        const auto search = GetDlgItem(view, 11);
        const auto compose = GetDlgItem(view, 17);
        const auto clear = GetDlgItem(view, 12);
        const auto saveFilter = GetDlgItem(view, 20);
        RECT searchRect{};
        RECT composeRect{};
        RECT saveRect{};
        GetWindowRect(search, &searchRect);
        GetWindowRect(compose, &composeRect);
        GetWindowRect(saveFilter, &saveRect);
        Expect(search && compose && clear && saveFilter && !IsWindowVisible(clear) &&
               IsWindowVisible(GetDlgItem(view, 16)) && IsWindowVisible(GetDlgItem(view, 18)) &&
               IsWindowVisible(GetDlgItem(view, 19)) && IsWindowVisible(GetDlgItem(view, 21)) &&
               IsWindowVisible(search) && IsWindowVisible(compose) && IsWindowVisible(saveFilter) &&
               saveRect.left >= searchRect.right && composeRect.top > searchRect.bottom,
               "the filter box keeps save on its right, and the filter menu sits with the other buttons");
        // "?" sits between the search box and the save button, and opens the search grammar.
        const auto help = GetDlgItem(view, 22);
        RECT helpRect{};
        GetWindowRect(help, &helpRect);
        Expect(help && IsWindowVisible(help) && helpRect.left >= searchRect.right &&
               saveRect.left >= helpRect.right, "the help button sits next to the search box");
        WithDialog([&] { SendMessageW(view, WM_COMMAND, MAKEWPARAM(22, BN_CLICKED), 0); }, [&](HWND dialog) {
            Expect(Text(dialog) == L"搜索语法", "the help button opens the search grammar");
            bool listed = false;
            for (HWND child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
                if (Text(child).find(L"parent:") != std::wstring::npos) listed = true;
            Expect(listed, "the search grammar lists the parent filter");
            Snapshot(dialog, L"search-help");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        SetFocus(search);
        for (const wchar_t character : std::wstring(L"hello")) {
            SendMessageW(search, WM_CHAR, character, 0);
            Pump();
        }
        Expect(Text(search) == L"hello", "the search box accepts typed text");
        SendMessageW(search, WM_KEYDOWN, VK_RETURN, 0);
        Pump();
        Expect(Read(org / L"inbox.org").empty(), "enter in the search box does not add a task");
        SetWindowTextW(search, L"missing-title");
        InvalidateRect(view, nullptr, FALSE);
        UpdateWindow(view);
        DoubleClick(view);
        Pump();
        Expect(!FindDialog(), "a search that matches nothing leaves no row to open");
        SetWindowTextW(search, L"");

        // The search box narrows the loaded list by level: and parent: without reading the
        // files again. file000.org holds a headline, a child of it, and a checkbox under that.
        settings.filter = L"file:file000.org";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "filter to the nested file");
        plugin->reload(view);
        const auto firstRow = [&](const wchar_t* query, const wchar_t* title, const char* message) {
            SetWindowTextW(search, query);
            InvalidateRect(view, nullptr, FALSE);
            UpdateWindow(view);
            WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
                Expect(Text(dialog, 4102) == title, message);
                SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
            });
        };
        firstRow(L"level:1", L"QA needle 编辑任务", "level:1 keeps the top headline");
        firstRow(L"level:2", L"子任务", "level:2 keeps the child headline");
        firstRow(L"level:3", L"QA checkbox", "a checkbox is one level below its headline");
        firstRow(L"parent:needle", L"子任务", "parent: keeps the entry under the headline");
        firstRow(L"under:needle level:3", L"QA checkbox", "under: keeps what is below the headline");
        firstRow(L"", L"QA needle 编辑任务", "children stay folded under their parent");
        // The + sits at the left of a parent row. Opening it lists the child under it.
        SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(26, RowY(0)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(26, RowY(0)));
        SetWindowTextW(search, L"");
        InvalidateRect(view, nullptr, FALSE);
        UpdateWindow(view);
        SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(46, RowY(1)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(46, RowY(1)));
        UpdateWindow(view);
        Snapshot(view, L"tree-guides");
        SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(46, RowY(1)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(46, RowY(1)));
        WithDialog([&] { DoubleClick(view, 1); }, [&](HWND dialog) {
            Expect(Text(dialog, 4102) == L"子任务", "opening the level mark shows the child");
            SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        });
        SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(26, RowY(0)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(26, RowY(0)));
        DoubleClick(view, 1);
        Pump();
        Expect(!FindDialog(), "closing the level mark hides the child");
        SetWindowTextW(search, L"");
        settings.filter = L"title:needle";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "restore the fixed filter");
        plugin->reload(view);

        InvalidateRect(view, nullptr, FALSE);
        UpdateWindow(view);
        WithDialog([&] { DoubleClick(view); }, [&](HWND dialog) {
            Expect(Text(dialog) == L"可视化编辑条目", "dynamic dialog title is aligned");
            Expect(Text(dialog, 4102) == L"QA needle 编辑任务", "double click opens the selected Org item");
            Expect(Text(dialog, 4115).find(L"\r\n") != std::wstring::npos && !GetDlgItem(dialog, 4120),
                   "the whole entry keeps its line breaks and the command box stays out of the editor");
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
               source.find(":测试:") != std::string::npos && source.find("编辑任务") == std::string::npos,
               "visual editor writes fields and preserves body and properties");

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
            Expect(count == 207, "move picker lists every Org file, including the current one");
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
            SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        });
        Expect(Read(org / L"target.org").find("QA needle") != std::string::npos, "cancel keeps the Org item");

        settings.filter.clear();
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "clear the fixed filter");
        plugin->reload(view);
        SetWindowTextW(search, L"");
        for (int index = 0; index < 500; ++index) SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
        Pump();
        WithDialog([&] { DoubleClick(view, 5); }, [&](HWND dialog) {
            // Folded children drop a couple of rows, so the last page is not one fixed title.
            Expect(Text(dialog, 4102).find(L"Task 20") != std::wstring::npos,
                   "scroll reaches items beyond the old 300 item cap");
            SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        });
        for (int index = 0; index < 500; ++index) SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
        settings.filter = L"file:file011.org";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "filter two sibling tasks");
        plugin->reload(view);
        SetWindowTextW(search, L"");
        SendMessageW(view, WM_LBUTTONDOWN, MK_CONTROL, MAKELPARAM(120, RowY(0)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(120, RowY(0)));
        SendMessageW(view, WM_LBUTTONDOWN, MK_CONTROL, MAKELPARAM(120, RowY(1)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(120, RowY(1)));
        WithPrompt([&] {
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(18, BN_CLICKED), 0);
        }, [&](HWND dialog) {
            Expect(Text(dialog, 4300).find(L"2") != std::wstring::npos, "ctrl-click delete confirms both items");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        Expect(Read(org / L"file011.org").find("Task 011") == std::string::npos,
               "ctrl-click delete removes both siblings");

        settings.filter = L"file:file010.org";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "filter the multi-select pair");
        plugin->reload(view);
        SendMessageW(view, WM_COMMAND, MAKEWPARAM(19, BN_CLICKED), 0);
        SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(120, RowY(0)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(120, RowY(0)));
        SendMessageW(view, WM_LBUTTONDOWN, 0, MAKELPARAM(120, RowY(1)));
        SendMessageW(view, WM_LBUTTONUP, 0, MAKELPARAM(120, RowY(1)));
        WithPrompt([&] {
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(18, BN_CLICKED), 0);
        }, [&](HWND dialog) {
            Expect(Text(dialog, 4300).find(L"2") != std::wstring::npos, "multi-select delete confirms both items");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        Expect(Read(org / L"file010.org").find("Task 010") == std::string::npos,
               "the multi-select button deletes every selected item");

        settings.filter = L"title:needle";
        Expect(store.SaveText("notes-config", todo::SerializeSettings(settings)), "restore the fixed filter");
        plugin->reload(view);
        SetWindowTextW(search, L"tag:work");
        WithDialog([&] {
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(20, BN_CLICKED), 0);
        }, [&](HWND dialog) {
            Expect(Text(dialog) == L"保存筛选", "saving a filter asks for a name");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
            Expect(IsWindow(dialog) && Text(dialog, 4402).find(L"名称") != std::wstring::npos,
                   "an empty filter name stays in the dialog");
            SetDlgItemTextW(dialog, 4401, L"工作");
            SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        });
        const auto savedFilters = store.ReadText("todo-filters");
        Expect(savedFilters && savedFilters->find(L"工作") != std::wstring::npos &&
               savedFilters->find(L"tag:work") != std::wstring::npos, "the named filter is stored on its own");
        SetWindowTextW(search, L"");
        WithMenu([&] {
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(21, BN_CLICKED), 0);
        }, [&](HWND menu) {
            wchar_t type[16]{};
            GetClassNameW(menu, type, 16);
            Expect(lstrcmpW(type, L"#32768") == 0, "the filter button opens the saved-filter menu");
            PostMessageW(menu, WM_KEYDOWN, VK_DOWN, 0);
            PostMessageW(menu, WM_KEYDOWN, VK_RETURN, 0);
        });
        Expect(Text(search) == L"tag:work", "choosing a saved filter fills the filter box");
        SetWindowTextW(search, L"");
        HWND shell = nullptr;
        HWND fence = nullptr;
        HWND floating = nullptr;
        shell = CreateWindowExW(WS_EX_TOOLWINDOW, hostClass.lpszClassName, L"待办围栏",
            WS_POPUP | WS_CLIPCHILDREN, 40, 40, 640, 480, nullptr, nullptr, hostClass.hInstance, nullptr);
        fence = CreateWindowExW(0, hostClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
            10, 10, 580, 440, shell, nullptr, hostClass.hInstance, nullptr);
        Expect(shell && fence, "create a desktop-style fence");
        DeskFencesTodoHost desktopHost = host;
        desktopHost.fence = fence;
        desktopHost.parent = fence;
        floating = plugin->create(&desktopHost, 0, 0, viewWidth, viewHeight);
        Expect(floating != nullptr, "create a fence-hosted todo view");
        ShowWindow(shell, SW_SHOWNA);
        const auto field = GetDlgItem(floating, 11);
        SendMessageW(field, WM_LBUTTONDOWN, 0, MAKELPARAM(8, 8));
        Pump();
        HWND popup = nullptr;
        EnumWindows([](HWND candidate, LPARAM parameter) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(candidate, &pid);
            if (pid != GetCurrentProcessId()) return TRUE;
            wchar_t name[64]{};
            GetClassNameW(candidate, name, 64);
            if (lstrcmpW(name, L"DeskFences.TodoTitlePopup") != 0) return TRUE;
            *reinterpret_cast<HWND*>(parameter) = candidate;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&popup));
        RECT fieldRect{};
        RECT popupRect{};
        GetWindowRect(field, &fieldRect);
        GetWindowRect(popup, &popupRect);
        Expect(popup && EqualRect(&fieldRect, &popupRect), "clicking the field opens the editor on it");
        SetWindowPos(fence, nullptr, 90, 70, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        Pump();
        GetWindowRect(field, &fieldRect);
        GetWindowRect(popup, &popupRect);
        Expect(EqualRect(&fieldRect, &popupRect), "the editor follows the fence instead of staying behind");
        plugin->destroy(floating);
        DestroyWindow(shell);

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
