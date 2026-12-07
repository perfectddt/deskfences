#include "todo_plugin_api.h"

#include "org_tasks.h"
#include "plugin_store.h"
#include "text_match.h"
#include "todo_tasks.h"

#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <utility>
#include <string>
#include <vector>

namespace {
constexpr wchar_t viewClass[] = L"DeskFences.TodoPlugin";
constexpr int draftId = 11;
constexpr int clearId = 12;
constexpr int editId = 13;
constexpr int moveId = 14;
constexpr int dateId = 15;

struct View {
    DeskFencesTodoHost host;
    std::wstring layoutFile;
    HWND window = nullptr;
    HWND draft = nullptr;
    HWND clear = nullptr;
    std::array<HWND, 3> actions{};
    std::array<HWND, 4> filters{};
    todo::Settings settings;
    std::vector<todo::Item> items;
    std::vector<std::size_t> visible;
    todo::View filter = todo::View::All;
    bool org = false;
    int hot = -1;
    int selected = -1;
    int scroll = 0;
    int revealed = -1;
    int press = -1;
    int pressX = 0;
    bool sliding = false;
    int pressAction = -1;
    std::vector<std::byte> dialogBytes;
};


View* From(HWND window) {
    return reinterpret_cast<View*>(GetWindowLongPtrW(window, GWLP_USERDATA));
}

int Scale(const View& view, int value) {
    return MulDiv(value, std::max(96, view.host.dpi), 96);
}

void Report(View& view, const wchar_t* text) {
    if (view.host.status) view.host.status(view.host.context, text);
}

std::wstring QueryText(const View& view) {
    if (!view.draft) return view.settings.filter;
    const int length = GetWindowTextLengthW(view.draft);
    std::wstring typed(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    typed.resize(GetWindowTextW(view.draft, typed.data(), length + 1));
    const auto query = text::Trim(std::wstring_view(typed));
    if (query.empty()) return view.settings.filter;
    if (view.settings.filter.empty()) return std::wstring(query);
    return view.settings.filter + L" " + std::wstring(query);
}

void PaintField(const View& view, HWND field, HDC dc) {
    RECT rect{};
    GetClientRect(field, &rect);
    const COLORREF fill = RGB(
        std::min(255, GetRValue(view.host.body) + 18),
        std::min(255, GetGValue(view.host.body) + 22),
        std::min(255, GetBValue(view.host.body) + 28));
    SetDCBrushColor(dc, fill);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetTextColor(dc, view.host.ink);
    SetBkColor(dc, fill);
}

LRESULT CALLBACK FieldProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                           UINT_PTR, DWORD_PTR data) {
    auto* view = reinterpret_cast<View*>(data);
    if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC) {
        if (!view) return DefSubclassProc(window, message, wParam, lParam);
        const auto dc = reinterpret_cast<HDC>(wParam);
        PaintField(*view, window, dc);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    if (message == WM_NCPAINT && view) {
        const auto dc = GetWindowDC(window);
        RECT rect{};
        GetWindowRect(window, &rect);
        OffsetRect(&rect, -rect.left, -rect.top);
        const COLORREF edge = RGB(
            std::min(255, GetRValue(view->host.ink) * 2 / 5 + GetRValue(view->host.body) * 3 / 5),
            std::min(255, GetGValue(view->host.ink) * 2 / 5 + GetGValue(view->host.body) * 3 / 5),
            std::min(255, GetBValue(view->host.ink) * 2 / 5 + GetBValue(view->host.body) * 3 / 5));
        SetDCBrushColor(dc, view->host.body);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetDCPenColor(dc, edge);
        SelectObject(dc, GetStockObject(DC_PEN));
        SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        RoundRect(dc, rect.left, rect.top, rect.right - 1, rect.bottom - 1, Scale(*view, 8), Scale(*view, 8));
        ReleaseDC(window, dc);
        return 0;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

std::wstring StatusText(const orgtasks::ReadResult& result) {
    if (result.missing) return L"找不到 Org 文件夹";
    if (!result.limited) return {};
    return L"有文件超过 8 MB 或无法读取，已跳过。其余 " +
        std::to_wstring(result.items.size()) + L" 项已全部显示。";
}

void Load(View& view) {
    plugins::Store store(view.layoutFile);
    view.settings = {};
    if (const auto stored = store.ReadText("notes-config"))
        if (const auto parsed = todo::ParseSettings(*stored)) view.settings = *parsed;
    view.org = !view.settings.orgFolder.empty();
    if (!view.org) {
        const auto stored = store.ReadNotes(plugins::bundledNotesId);
        view.items = stored ? todo::ParseLocal(*stored) : std::vector<todo::Item>{};
        Report(view, L"");
        return;
    }
    const auto result = orgtasks::ReadFolder(view.settings.orgFolder, view.settings.filter);
    view.items = result.missing ? std::vector<todo::Item>{} : todo::FromOrg(result);
    Report(view, StatusText(result).c_str());
}

void SaveLocal(View& view) {
    if (view.org) return;
    plugins::Store store(view.layoutFile);
    Report(view, store.SaveNotes(plugins::bundledNotesId, todo::SerializeLocal(view.items)) ? L"" : L"\u5f85\u529e\u4fdd\u5b58\u5931\u8d25");
}

void Reload(View& view) {
    Load(view);
    InvalidateRect(view.window, nullptr, FALSE);
    if (view.host.changed) view.host.changed(view.host.context);
}

RECT Content(const View& view) {
    RECT area{};
    GetClientRect(view.window, &area);
    area.top += Scale(view, 76);
    return area;
}

int RowHeight(const View& view) {
    return Scale(view, 34);
}

COLORREF PriorityColor(const todo::Item& item) {
    switch (towupper(item.priority)) {
    case L'A': return RGB(214, 69, 80);
    case L'B': return RGB(214, 146, 48);
    case L'C': return RGB(196, 168, 48);
    default: return item.mark == L'x' ? RGB(72, 150, 96) : RGB(58, 126, 196);
    }
}

void Paint(View& view, HDC dc) {
    RECT client{};
    GetClientRect(view.window, &client);
    const int saved = SaveDC(dc);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, view.host.body);
    SetDCPenColor(dc, view.host.body);
    Rectangle(dc, client.left, client.top, client.right, client.bottom);
    if (view.host.font) SelectObject(dc, view.host.font);
    SetBkMode(dc, TRANSPARENT);
    const RECT content = Content(view);
    view.visible.clear();
    const auto query = QueryText(view);
    const orgtasks::Matcher matcher(query);
    for (std::size_t index = 0; index < view.items.size(); ++index) {
        if (!todo::Visible(view.items[index], view.filter)) continue;
        if (!query.empty() && !matcher.Matches(todo::ToOrg(view.items[index]))) continue;
        view.visible.push_back(index);
    }
    const int rowHeight = RowHeight(view);
    const int capacity = std::max(1, static_cast<int>(content.bottom - content.top) / std::max(1, rowHeight));
    view.scroll = std::clamp(view.scroll, 0, std::max(0, static_cast<int>(view.visible.size()) - capacity));
    if (view.revealed >= static_cast<int>(view.visible.size())) view.revealed = -1;
    for (int row = 0; row < capacity; ++row) {
        const int visual = view.scroll + row;
        if (visual >= static_cast<int>(view.visible.size())) break;
        const auto& item = view.items[view.visible[static_cast<std::size_t>(visual)]];
        RECT card{content.left + Scale(view, 6), content.top + row * rowHeight + Scale(view, 2),
                  content.right - Scale(view, 6), content.top + (row + 1) * rowHeight - Scale(view, 2)};
        const bool done = item.mark == L'x';
        const COLORREF ink = done ? RGB((GetRValue(view.host.ink) + GetRValue(view.host.body) * 2) / 3,
            (GetGValue(view.host.ink) + GetGValue(view.host.body) * 2) / 3,
            (GetBValue(view.host.ink) + GetBValue(view.host.body) * 2) / 3) : view.host.ink;
        const COLORREF accent = item.color ? todo::MarkerColor(view.settings, item) : PriorityColor(item);
        if (visual == view.revealed) {
            constexpr const wchar_t* labels[]{L"\u7f16\u8f91", L"\u79fb\u52a8", L"\u65e5\u671f", L"\u5220\u9664"};
            const COLORREF colors[]{RGB(37, 99, 168), RGB(122, 74, 166), RGB(154, 112, 42), RGB(176, 58, 74)};
            const int width = std::max(1, static_cast<int>(card.right - card.left) / 4);
            for (int action = 0; action < 4; ++action) {
                RECT button{card.left + action * width, card.top,
                    action == 3 ? card.right : card.left + (action + 1) * width, card.bottom};
                SetDCBrushColor(dc, colors[action]);
                SetDCPenColor(dc, colors[action]);
                Rectangle(dc, button.left, button.top, button.right, button.bottom);
                SetTextColor(dc, RGB(255, 255, 255));
                DrawTextW(dc, labels[action], -1, &button, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            continue;
        }
        const COLORREF cardFill = RGB(
            std::min(255, GetRValue(view.host.body) + 10),
            std::min(255, GetGValue(view.host.body) + 12),
            std::min(255, GetBValue(view.host.body) + 16));
        SetDCBrushColor(dc, cardFill);
        SetDCPenColor(dc, RGB(
            std::min(255, GetRValue(view.host.body) + 28),
            std::min(255, GetGValue(view.host.body) + 32),
            std::min(255, GetBValue(view.host.body) + 40)));
        RoundRect(dc, card.left, card.top, card.right, card.bottom, Scale(view, 8), Scale(view, 8));
        SetDCBrushColor(dc, accent);
        SetDCPenColor(dc, accent);
        Rectangle(dc, card.left + Scale(view, 4), card.top + Scale(view, 6),
                  card.left + Scale(view, 8), card.bottom - Scale(view, 6));
        RECT box{card.left + Scale(view, 16), card.top + Scale(view, 8),
                 card.left + Scale(view, 32), card.bottom - Scale(view, 8)};
        SetDCPenColor(dc, ink);
        SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        RoundRect(dc, box.left, box.top, box.right, box.bottom, Scale(view, 4), Scale(view, 4));
        SetTextColor(dc, ink);
        if (done) DrawTextW(dc, L"\x2713", -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RECT label{box.right + Scale(view, 8), card.top, card.right - Scale(view, 8), card.bottom};
        const auto caption = item.file.empty() ? item.text : item.text + L"  \u00b7  " + item.file;
        DrawTextW(dc, caption.c_str(), -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (done && label.right > label.left) {
            RECT measured = label;
            DrawTextW(dc, caption.c_str(), -1, &measured, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
            const int y = (label.top + label.bottom) / 2;
            MoveToEx(dc, label.left, y, nullptr);
            LineTo(dc, std::min(label.right, measured.right), y);
        }
    }
    RestoreDC(dc, saved);
}

RECT RowCard(const View& view, int visual) {
    const RECT content = Content(view);
    const int row = visual - view.scroll;
    const int rowHeight = RowHeight(view);
    return {content.left + Scale(view, 6), content.top + row * rowHeight + Scale(view, 2),
            content.right - Scale(view, 6), content.top + (row + 1) * rowHeight - Scale(view, 2)};
}

RECT CheckBox(const View& view, int visual) {
    const RECT card = RowCard(view, visual);
    return {card.left + Scale(view, 18), card.top + Scale(view, 8),
            card.left + Scale(view, 34), card.bottom - Scale(view, 8)};
}

orgtasks::Edit EditFrom(const todo::Item& item) {
    orgtasks::Edit edit;
    edit.title = item.text;
    edit.status = item.status.empty() ? (item.mark == L'x' ? L"DONE" : L"TODO") : item.status;
    edit.priority = item.priority;
    edit.tags = item.tags;
    edit.scheduled = item.scheduled;
    edit.deadline = item.deadline;
    return edit;
}

bool WriteItem(View& view, std::size_t index, const orgtasks::Edit& edit) {
    if (index >= view.items.size()) return false;
    auto& item = view.items[index];
    if (!view.org) {
        item.text = edit.title;
        item.mark = text::EqualFolded(edit.status, L"DONE") ? L'x' : L' ';
        item.priority = edit.priority;
        item.color = edit.priority >= L'A' && edit.priority <= L'H' ? edit.priority - L'A' + 1 : 0;
        item.tags = edit.tags;
        item.scheduled = edit.scheduled;
        item.deadline = edit.deadline;
        item.status = edit.status;
        if (edit.body) item.body = *edit.body;
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return true;
    }
    const auto result = orgtasks::Update(view.settings.orgFolder, item.anchor, edit);
    Report(view, result == orgtasks::Result::Ok ? L"" : L"Org 写回失败，原文已保留。");
    if (result == orgtasks::Result::Ok) Reload(view);
    return result == orgtasks::Result::Ok;
}

std::wstring FieldText(HWND dialog, int id) {
    const HWND field = GetDlgItem(dialog, id);
    const int length = GetWindowTextLengthW(field);
    std::wstring text(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    text.resize(GetWindowTextW(field, text.data(), length + 1));
    return std::wstring(text::Trim(std::wstring_view(text)));
}

void FillChoice(HWND dialog, int id, const wchar_t* const* values, int count, const std::wstring& selected) {
    const HWND list = GetDlgItem(dialog, id);
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    int chosen = 0;
    for (int index = 0; index < count; ++index) {
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(values[index]));
        if (text::EqualFolded(values[index], selected)) chosen = index;
    }
    SendMessageW(list, CB_SETCURSEL, chosen, 0);
}

std::wstring Choice(HWND dialog, int id) {
    std::array<wchar_t, 32> text{};
    GetDlgItemTextW(dialog, id, text.data(), static_cast<int>(text.size()));
    const auto value = text::Trim(std::wstring_view(text.data()));
    const auto dot = value.find(L'·');
    return std::wstring(text::Trim(dot == value.npos ? value : value.substr(0, dot)));
}

std::vector<std::wstring> SplitTags(std::wstring_view text) {
    std::vector<std::wstring> tags;
    std::wstring current;
    const auto push = [&] {
        const auto tag = text::Trim(std::wstring_view(current));
        if (!tag.empty()) tags.emplace_back(tag);
        current.clear();
    };
    for (const auto character : text) {
        if (character == L',' || character == L'，' || character == L' ' || character == L':' || character == L'：') push();
        else current += character;
    }
    push();
    return tags;
}

std::wstring JoinTags(const std::vector<std::wstring>& tags) {
    std::wstring text;
    for (const auto& tag : tags) {
        if (!text.empty()) text += L", ";
        text += tag;
    }
    return text;
}

bool ValidDate(std::wstring_view date) {
    if (date.empty()) return true;
    if (date.size() != 10 || date[4] != L'-' || date[7] != L'-') return false;
    for (std::size_t index = 0; index < date.size(); ++index) {
        if (index != 4 && index != 7 && (date[index] < L'0' || date[index] > L'9')) return false;
    }
    const int year = (date[0] - L'0') * 1000 + (date[1] - L'0') * 100 + (date[2] - L'0') * 10 + date[3] - L'0';
    const int month = (date[5] - L'0') * 10 + date[6] - L'0';
    const int day = (date[8] - L'0') * 10 + date[9] - L'0';
    if (year < 1601 || month < 1 || month > 12 || day < 1) return false;
    constexpr int days[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int maximum = days[month - 1] + (month == 2 && (year % 400 == 0 || (year % 4 == 0 && year % 100 != 0)) ? 1 : 0);
    return day <= maximum;
}

struct EditorState {
    View* view = nullptr;
    std::size_t index = 0;
    HFONT font = nullptr;
    std::wstring originalBody;
    bool checkbox = false;
};

// Resolves the folder new images are copied into. Settings.imageFolder wins when
// set; otherwise the .org file's own directory so [[file:a.png]] stays relative.
std::filesystem::path ImageFolderFor(const EditorState& state) {
    if (!state.view->settings.imageFolder.empty()) return state.view->settings.imageFolder;
    const auto& item = state.view->items[state.index];
    if (!item.path.empty()) return item.path.parent_path();
    return state.view->settings.orgFolder;
}

void InsertImageLinks(HWND dialog, const std::vector<std::wstring>& links) {
    if (links.empty()) return;
    std::wstring markup;
    for (const auto& link : links) {
        if (!markup.empty()) markup += L"\r\n";
        markup += L"[[file:" + link + L"]]";
    }
    const HWND body = GetDlgItem(dialog, 4115);
    DWORD start = 0, end = 0;
    SendMessageW(body, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    const int length = GetWindowTextLengthW(body);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    text.resize(GetWindowTextW(body, text.data(), length + 1));
    std::wstring insertion;
    if (start > 0 && text[start - 1] != L'\n') insertion += L"\r\n";
    insertion += markup;
    if (end < text.size() && text[end] != L'\r' && text[end] != L'\n') insertion += L"\r\n";
    SendMessageW(body, EM_SETSEL, start, end);
    SendMessageW(body, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(insertion.c_str()));
    SetFocus(body);
}

void ChooseAndInsertImages(HWND dialog, EditorState& state) {
    std::array<wchar_t, 32768> filename{};
    OPENFILENAMEW chooser{};
    chooser.lStructSize = sizeof(chooser);
    chooser.hwndOwner = dialog;
    chooser.lpstrFilter = L"图片 (*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.webp)\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.webp\0\0";
    chooser.lpstrFile = filename.data();
    chooser.nMaxFile = static_cast<DWORD>(filename.size());
    chooser.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    if (!GetOpenFileNameW(&chooser)) return;
    const auto destination = ImageFolderFor(state);
    if (destination.empty()) {
        SetDlgItemTextW(dialog, 4113, L"无法确定图片存放目录，请先在待办设置里配置。");
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(destination, error);
    if (error) {
        SetDlgItemTextW(dialog, 4113, L"无法创建图片存放目录。");
        return;
    }
    std::vector<std::wstring> links;
    const wchar_t* cursor = filename.data();
    const std::wstring first = cursor;
    cursor += first.size() + 1;
    std::vector<std::filesystem::path> sources;
    if (*cursor) {
        const std::filesystem::path directory(first);
        while (*cursor) {
            sources.push_back(directory / cursor);
            cursor += std::char_traits<wchar_t>::length(cursor) + 1;
        }
    } else {
        sources.push_back(first);
    }
    const auto& owner = state.view->items[state.index];
    for (const auto& source : sources) {
        auto targetName = source.filename();
        auto target = destination / targetName;
        for (int suffix = 1; std::filesystem::exists(target, error) && suffix < 100; ++suffix) {
            target = destination / (targetName.stem().native() + L"-" + std::to_wstring(suffix) + targetName.extension().native());
        }
        std::filesystem::copy_file(source, target, std::filesystem::copy_options::none, error);
        if (error) {
            SetDlgItemTextW(dialog, 4113, (L"复制失败：" + source.filename().wstring()).c_str());
            break;
        }
        std::error_code relError;
        auto relative = std::filesystem::relative(target, owner.path.parent_path(), relError);
        if (relError || relative.empty()) relative = target.filename();
        auto link = relative.generic_wstring();
        links.push_back(std::move(link));
    }
    if (!links.empty()) {
        InsertImageLinks(dialog, links);
        SetDlgItemTextW(dialog, 4113, (L"已插入 " + std::to_wstring(links.size()) + L" 张图片；点击\"写回\"保存。").c_str());
    }
}

INT_PTR CALLBACK VisualProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* state = reinterpret_cast<EditorState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        const auto& item = state->view->items[state->index];
        state->checkbox = item.checkbox;
        SetDlgItemTextW(dialog, 4102, item.text.c_str());
        constexpr const wchar_t* statuses[]{L"TODO", L"NEXT", L"DONE", L"CNCL"};
        constexpr const wchar_t* priorities[]{L"无优先级", L"A", L"B", L"C"};
        FillChoice(dialog, 4105, statuses, 4, item.status.empty() ? L"TODO" : item.status);
        FillChoice(dialog, 4107, priorities, 4, item.priority ? std::wstring(1, item.priority) : L"无优先级");
        SetDlgItemTextW(dialog, 4108, JoinTags(item.tags).c_str());
        SetDlgItemTextW(dialog, 4110, item.scheduled.c_str());
        SetDlgItemTextW(dialog, 4112, item.deadline.c_str());
        const auto source = item.file.empty() ? L"本机待办" : item.file.c_str();
        SetDlgItemTextW(dialog, 4101, source);
        if (!state->checkbox && state->view->org) {
            const auto body = orgtasks::ReadBody(state->view->settings.orgFolder, item.anchor);
            state->originalBody = body.value_or(L"");
        } else if (!state->checkbox) {
            state->originalBody = item.body;
        }
        SetDlgItemTextW(dialog, 4115, state->originalBody.c_str());
        const bool readOnly = state->checkbox;
        EnableWindow(GetDlgItem(dialog, 4115), !readOnly);
        EnableWindow(GetDlgItem(dialog, 4116), !readOnly);
        SetDlgItemTextW(dialog, 4113, state->checkbox ? L"复选框条目；保存会更新勾选状态。" :
            L"标题、状态、优先级、标签、日期与正文写回原 Org 文件。");
        for (const int id : {4102, 4105, 4107, 4108, 4110, 4112, 4115}) {
            if (state->view->host.font) SendDlgItemMessageW(dialog, id, WM_SETFONT,
                reinterpret_cast<WPARAM>(state->view->host.font), FALSE);
        }
        return TRUE;
    }
    auto* state = reinterpret_cast<EditorState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!state || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (LOWORD(wParam) == 4116) {
        ChooseAndInsertImages(dialog, *state);
        return TRUE;
    }
    if (LOWORD(wParam) != IDOK) return FALSE;
    const auto title = FieldText(dialog, 4102);
    if (title.empty()) {
        SetDlgItemTextW(dialog, 4113, L"标题不能为空。");
        return TRUE;
    }
    auto edit = EditFrom(state->view->items[state->index]);
    edit.title = title;
    edit.status = Choice(dialog, 4105);
    if (edit.status.empty()) edit.status = L"TODO";
    const auto priority = Choice(dialog, 4107);
    edit.priority = priority == L"无优先级" || priority.empty() ? 0 : priority.front();
    edit.tags = SplitTags(FieldText(dialog, 4108));
    edit.scheduled = FieldText(dialog, 4110);
    edit.deadline = FieldText(dialog, 4112);
    if (!ValidDate(edit.scheduled) || !ValidDate(edit.deadline)) {
        SetDlgItemTextW(dialog, 4113, L"日期格式为 YYYY-MM-DD，可留空。");
        return TRUE;
    }
    if (!state->checkbox) {
        const HWND body = GetDlgItem(dialog, 4115);
        const int length = GetWindowTextLengthW(body);
        std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
        text.resize(GetWindowTextW(body, text.data(), length + 1));
        edit.body = std::move(text);
    }
    if (WriteItem(*state->view, state->index, edit)) EndDialog(dialog, IDOK);
    else SetDlgItemTextW(dialog, 4113, L"写回失败，原文已保留。");
    return TRUE;
}

enum class FieldKind { Label, Edit, Multiline, Choice, Okay, Cancel, Button };
struct Field {
    FieldKind kind;
    int id;
    const wchar_t* label;
    short x, y, width, height;
};

DLGTEMPLATE* DialogTemplate(std::vector<std::byte>& bytes, const wchar_t* title, short width, short height,
                            const Field* fields, std::size_t count) {
    bytes.clear();
    const auto align = [&bytes] {
        while (bytes.size() % sizeof(DWORD)) bytes.push_back(std::byte{0});
    };
    const auto add = [&](const auto& value) {
        const auto* raw = reinterpret_cast<const std::byte*>(&value);
        bytes.insert(bytes.end(), raw, raw + sizeof(value));
    };
    const auto text = [&](const wchar_t* value) {
        while (bytes.size() % sizeof(wchar_t)) bytes.push_back(std::byte{0});
        const auto length = (lstrlenW(value) + 1) * sizeof(wchar_t);
        const auto* raw = reinterpret_cast<const std::byte*>(value);
        bytes.insert(bytes.end(), raw, raw + length);
    };
    DLGTEMPLATE dialog{};
    dialog.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    dialog.cx = width;
    dialog.cy = height;
    add(dialog);
    const auto countAt = bytes.size() - sizeof(DLGTEMPLATE) + offsetof(DLGTEMPLATE, cdit);
    add(static_cast<WORD>(0));
    add(static_cast<WORD>(0));
    text(title);
    add(static_cast<WORD>(9));
    text(L"Microsoft YaHei UI");
    *reinterpret_cast<WORD*>(bytes.data() + countAt) = static_cast<WORD>(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto& field = fields[index];
        align();
        DLGITEMTEMPLATE item{};
        item.style = WS_CHILD | WS_VISIBLE;
        item.x = field.x;
        item.y = field.y;
        item.cx = field.width;
        item.cy = field.height;
        item.id = static_cast<WORD>(field.id);
        WORD controlClass = 0x0082;
        switch (field.kind) {
        case FieldKind::Label:
            item.style |= SS_LEFT;
            break;
        case FieldKind::Edit:
            item.style |= ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP;
            controlClass = 0x0081;
            break;
        case FieldKind::Multiline:
            item.style |= ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | WS_BORDER | WS_TABSTOP;
            controlClass = 0x0081;
            break;
        case FieldKind::Choice:
            item.style |= CBS_DROPDOWNLIST | WS_TABSTOP;
            controlClass = 0x0085;
            break;
        case FieldKind::Okay:
            item.style |= BS_DEFPUSHBUTTON | WS_TABSTOP;
            controlClass = 0x0080;
            break;
        case FieldKind::Cancel:
            item.style |= BS_PUSHBUTTON | WS_TABSTOP;
            controlClass = 0x0080;
            break;
        case FieldKind::Button:
            item.style |= BS_PUSHBUTTON | WS_TABSTOP;
            controlClass = 0x0080;
            break;
        }
        add(item);
        add(static_cast<WORD>(0xFFFF));
        add(controlClass);
        text(field.label);
        add(static_cast<WORD>(0));
    }
    return reinterpret_cast<DLGTEMPLATE*>(bytes.data());
}

INT_PTR ShowDialog(View& view, const wchar_t* title, short width, short height,
                   const Field* fields, std::size_t count, DLGPROC procedure, LPARAM state) {
    const auto* resource = DialogTemplate(view.dialogBytes, title, width, height, fields, count);

    if (view.host.dialog) return view.host.dialog(view.host.context, GetModuleHandleW(nullptr),
                                                  resource, view.window, procedure, state);
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), resource, view.window, procedure, state);
}
void ShowVisualEditor(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    view.revealed = -1;
    const auto index = view.visible[static_cast<std::size_t>(visual)];
    EditorState state{};
    state.view = &view;
    state.index = index;
    const Field fields[]{
        {FieldKind::Label, 4100, L"修改常用 Org 字段；原有属性抽屉会保留。", 8, 6, 250, 10},
        {FieldKind::Label, 4101, L"", 8, 20, 250, 10},
        {FieldKind::Label, 4103, L"标题", 8, 34, 40, 12},
        {FieldKind::Edit, 4102, L"", 52, 32, 214, 14},
        {FieldKind::Label, 4104, L"状态", 8, 52, 40, 12},
        {FieldKind::Choice, 4105, L"", 52, 50, 100, 80},
        {FieldKind::Label, 4106, L"优先级", 158, 52, 36, 12},
        {FieldKind::Choice, 4107, L"", 196, 50, 70, 80},
        {FieldKind::Label, 4109, L"标签", 8, 70, 40, 12},
        {FieldKind::Edit, 4108, L"", 52, 68, 214, 14},
        {FieldKind::Label, 4111, L"计划", 8, 88, 44, 12},
        {FieldKind::Edit, 4110, L"", 52, 86, 90, 14},
        {FieldKind::Label, 4114, L"截止", 148, 88, 36, 12},
        {FieldKind::Edit, 4112, L"", 184, 86, 82, 14},
        {FieldKind::Label, 4117, L"正文与备注", 8, 108, 120, 12},
        {FieldKind::Button, 4116, L"插入图片", 196, 106, 70, 14},
        {FieldKind::Multiline, 4115, L"", 8, 124, 258, 96},
        {FieldKind::Label, 4113, L"", 8, 226, 258, 12},
        {FieldKind::Okay, IDOK, L"写回", 164, 244, 52, 16},
        {FieldKind::Cancel, IDCANCEL, L"取消", 220, 244, 46, 16},
    };
    ShowDialog(view, L"可视化编辑条目", 274, 268, fields, std::size(fields),
        VisualProc, reinterpret_cast<LPARAM>(&state));
}

struct MoveState {
    View* view = nullptr;
    std::size_t index = 0;
    std::vector<std::filesystem::path> files;
};

INT_PTR CALLBACK MoveProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* state = reinterpret_cast<MoveState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        const HWND list = GetDlgItem(dialog, 4102);
        for (const auto& file : state->files)
            SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(file.filename().c_str()));
        if (!state->files.empty()) SendMessageW(list, CB_SETCURSEL, 0, 0);
        return TRUE;
    }
    auto* state = reinterpret_cast<MoveState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!state || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (LOWORD(wParam) != IDOK) return FALSE;
    const auto selected = SendDlgItemMessageW(dialog, 4102, CB_GETCURSEL, 0, 0);
    if (selected < 0 || static_cast<std::size_t>(selected) >= state->files.size()) return TRUE;
    orgtasks::MoveTarget target;
    target.file = state->files[static_cast<std::size_t>(selected)];
    const auto result = orgtasks::Move(state->view->settings.orgFolder,
        state->view->items[state->index].anchor, target);
    Report(*state->view, result == orgtasks::Result::Ok ? L"" : L"移动失败，原文已保留。");
    if (result == orgtasks::Result::Ok) {
        EndDialog(dialog, IDOK);
        Reload(*state->view);
    }
    return TRUE;
}

void MoveItem(View& view, int visual) {
    if (!view.org || visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    MoveState state{&view, view.visible[static_cast<std::size_t>(visual)], {}};
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator entry(view.settings.orgFolder,
             std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && entry != end; entry.increment(error)) {
        if (!entry->is_regular_file(error) || error) continue;
        auto extension = entry->path().extension().wstring();
        for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
        if (extension == L".org" && entry->path() != view.items[state.index].path) state.files.push_back(entry->path());
    }
    if (state.files.empty()) {
        Report(view, L"没有可移动到的 Org 文件。");
        return;
    }
    const Field fields[]{
        {FieldKind::Label, 4100, L"移动到所选文件末尾", 8, 8, 200, 12},
        {FieldKind::Choice, 4102, L"", 8, 24, 204, 80},
        {FieldKind::Okay, IDOK, L"移动", 112, 52, 48, 16},
        {FieldKind::Cancel, IDCANCEL, L"取消", 164, 52, 48, 16},
    };
    ShowDialog(view, L"移动 Org 条目", 220, 78, fields, std::size(fields),
        MoveProc, reinterpret_cast<LPARAM>(&state));
}

void RemoveItem(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    const auto index = view.visible[static_cast<std::size_t>(visual)];
    if (!view.org) {
        view.items.erase(view.items.begin() + static_cast<std::ptrdiff_t>(index));
        view.revealed = -1;
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return;
    }
    const auto result = MessageBoxW(view.window, L"删除这条待办？Org 条目会移入回收站。",
        L"删除待办", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES
        ? orgtasks::Remove(view.settings.orgFolder, view.items[index].anchor) : orgtasks::Result::Rejected;
    Report(view, result == orgtasks::Result::Ok ? L"" : L"删除失败，原文已保留。");
    if (result == orgtasks::Result::Ok) Reload(view);
}

struct DateState { View* view = nullptr; std::size_t index = 0; };
INT_PTR CALLBACK DateProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* state = reinterpret_cast<DateState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        const auto& item = state->view->items[state->index];
        SetDlgItemTextW(dialog, 4201, item.scheduled.c_str());
        SetDlgItemTextW(dialog, 4202, item.deadline.c_str());
        return TRUE;
    }
    auto* state = reinterpret_cast<DateState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!state || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (LOWORD(wParam) != IDOK) return FALSE;
    auto edit = EditFrom(state->view->items[state->index]);
    edit.scheduled = FieldText(dialog, 4201);
    edit.deadline = FieldText(dialog, 4202);
    if (!ValidDate(edit.scheduled) || !ValidDate(edit.deadline)) {
        SetDlgItemTextW(dialog, 4203, L"日期格式为 YYYY-MM-DD，必须是有效日期。");
        return TRUE;
    }
    if (WriteItem(*state->view, state->index, edit)) EndDialog(dialog, IDOK);
    else SetDlgItemTextW(dialog, 4203, L"写回失败，原文已保留。");
    return TRUE;
}

void ShiftDate(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    DateState state{&view, view.visible[static_cast<std::size_t>(visual)]};
    const Field fields[]{
        {FieldKind::Label, 4200, L"日期格式：YYYY-MM-DD，可留空。", 8, 6, 204, 12},
        {FieldKind::Label, 4204, L"计划", 8, 24, 34, 12},
        {FieldKind::Edit, 4201, L"", 44, 22, 166, 14},
        {FieldKind::Label, 4205, L"截止", 8, 44, 34, 12},
        {FieldKind::Edit, 4202, L"", 44, 42, 166, 14},
        {FieldKind::Label, 4203, L"", 8, 64, 204, 12},
        {FieldKind::Okay, IDOK, L"保存", 108, 84, 48, 16},
        {FieldKind::Cancel, IDCANCEL, L"取消", 162, 84, 48, 16},
    };
    ShowDialog(view, L"设置计划与截止日期", 220, 108, fields, std::size(fields),
        DateProc, reinterpret_cast<LPARAM>(&state));
}

void RunSwipe(View& view, int visual, int action) {
    view.revealed = -1;
    if (action == 0) ShowVisualEditor(view, visual);
    else if (action == 1) MoveItem(view, visual);
    else if (action == 2) ShiftDate(view, visual);
    else RemoveItem(view, visual);
}

void Toggle(View& view, std::size_t index) {
    if (index >= view.items.size()) return;
    auto& item = view.items[index];
    if (!view.org) {
        item.mark = item.mark == L'x' ? L' ' : L'x';
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return;
    }
    orgtasks::Edit edit;
    edit.title = item.text;
    edit.status = item.mark == L'x' ? L"TODO" : L"DONE";
    edit.priority = item.priority;
    edit.tags = item.tags;
    edit.scheduled = item.scheduled;
    edit.deadline = item.deadline;
    const auto result = orgtasks::Update(view.settings.orgFolder, item.anchor, edit);
    Report(view, result == orgtasks::Result::Ok ? L"" : L"Org 写回失败");
    if (result == orgtasks::Result::Ok) Reload(view);
}

void Add(View& view) {
    const int length = GetWindowTextLengthW(view.draft);
    std::wstring draft(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    draft.resize(GetWindowTextW(view.draft, draft.data(), length + 1));
    const auto body = text::Trim(std::wstring_view(draft));
    if (body.empty()) return;
    if (!view.org) {
        todo::Item item;
        item.text = std::wstring(body);
        view.items.insert(view.items.begin(), std::move(item));
        SetWindowTextW(view.draft, L"");
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return;
    }
    const auto file = view.settings.orgFolder / L"inbox.org";
    const auto result = orgtasks::Add(view.settings.orgFolder, file, body);
    Report(view, result == orgtasks::Result::Ok ? L"" : L"Org \u65b0\u589e\u5931\u8d25");
    if (result == orgtasks::Result::Ok) {
        SetWindowTextW(view.draft, L"");
        Reload(view);
    }
}

LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* view = From(window);
    switch (message) {
    case WM_NCCREATE: {
        auto* created = reinterpret_cast<View*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        created->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
        return TRUE;
    }
    case WM_CREATE: {
        if (!view) return -1;
        view->draft = CreateWindowExW(0, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(draftId)), nullptr, nullptr);
        view->clear = CreateWindowExW(0, L"BUTTON", L"清除已完成", WS_CHILD | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(clearId)), nullptr, nullptr);
        const std::array<std::pair<int, const wchar_t*>, 3> actionLabels{{
            {editId, L"编辑"}, {moveId, L"移动"}, {dateId, L"日期"}}};
        for (std::size_t index = 0; index < actionLabels.size(); ++index) {
            view->actions[index] = CreateWindowExW(0, L"BUTTON", actionLabels[index].second,
                WS_CHILD | BS_OWNERDRAW, 0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(actionLabels[index].first)), nullptr, nullptr);
        }
        if (view->host.font) {
            SendMessageW(view->draft, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            SendMessageW(view->clear, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            for (const auto button : view->actions)
                SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
        }
        SetWindowSubclass(view->draft, FieldProc, 2, reinterpret_cast<DWORD_PTR>(view));
        Load(*view);
        SendMessageW(view->draft, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(
            view->org ? L"筛选：status:TODO priority:A tag:工作 file:inbox.org" : L"添加待办，按 Enter 保存"));
        ShowWindow(view->clear, view->org ? SW_HIDE : SW_SHOW);
        for (const auto button : view->actions) ShowWindow(button, view->org ? SW_SHOW : SW_HIDE);
        return 0;
    }
    case WM_SIZE: {
        if (!view) return 0;
        const int width = LOWORD(lParam);
        const int height = Scale(*view, 28);
        const int inset = Scale(*view, 8);
        const int gap = Scale(*view, 4);
        const int actionWidth = Scale(*view, 60);
        const int actionTop = inset;
        for (std::size_t index = 0; index < view->actions.size(); ++index) {
            MoveWindow(view->actions[index],
                std::max(0, width - static_cast<int>(index + 1) * (actionWidth + gap)),
                actionTop, actionWidth, height, TRUE);
        }
        const int reserved = view->org ? Scale(*view, 16) : Scale(*view, 120);
        const int draftTop = view->org ? actionTop + height + gap : Scale(*view, 40);
        MoveWindow(view->draft, inset, draftTop, std::max(0, width - reserved), height, TRUE);
        MoveWindow(view->clear, std::max(0, width - Scale(*view, 104)), draftTop, Scale(*view, 96), height, TRUE);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        if (view) {
            PaintField(*view, reinterpret_cast<HWND>(lParam), reinterpret_cast<HDC>(wParam));
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        return 0;
    case WM_DRAWITEM:
        if (view && (reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == clearId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == editId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == moveId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == dateId)) {
            const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            const int saved = SaveDC(item.hDC);
            const COLORREF fill = RGB(
                std::min(255, GetRValue(view->host.body) + 18),
                std::min(255, GetGValue(view->host.body) + 22),
                std::min(255, GetBValue(view->host.body) + 28));
            SetDCBrushColor(item.hDC, fill);
            SetDCPenColor(item.hDC, view->host.accent);
            RoundRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom,
                      Scale(*view, 8), Scale(*view, 8));
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, view->host.ink);
            if (view->host.font) SelectObject(item.hDC, view->host.font);
            wchar_t label[32]{};
            GetWindowTextW(item.hwndItem, label, 32);
            RECT text = item.rcItem;
            DrawTextW(item.hDC, label, -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            RestoreDC(item.hDC, saved);
            return TRUE;
        }
        return FALSE;
    case WM_COMMAND:
        if (!view) return 0;
        if (LOWORD(wParam) == draftId && HIWORD(wParam) == EN_CHANGE) {
            if (view->org) {
                view->revealed = -1;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        if (LOWORD(wParam) == clearId && !view->org) {
            std::erase_if(view->items, [](const auto& item) { return item.mark == L'x'; });
            SaveLocal(*view);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if ((LOWORD(wParam) == editId || LOWORD(wParam) == moveId || LOWORD(wParam) == dateId) && view->org) {
            if (view->selected < 0 || view->selected >= static_cast<int>(view->visible.size())) {
                Report(*view, L"请先点击选择一条待办。");
                return 0;
            }
            if (LOWORD(wParam) == editId) ShowVisualEditor(*view, view->selected);
            else if (LOWORD(wParam) == moveId) MoveItem(*view, view->selected);
            else ShiftDate(*view, view->selected);
            return 0;
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (!view) return 0;
        SetFocus(window);
        const RECT content = Content(*view);
        const int y = GET_Y_LPARAM(lParam);
        const int x = GET_X_LPARAM(lParam);
        if (y < content.top) return 0;
        const int visual = view->scroll + (y - content.top) / RowHeight(*view);
        if (visual < 0 || visual >= static_cast<int>(view->visible.size())) {
            view->revealed = -1;
            view->selected = -1;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        view->selected = visual;
        const RECT card = RowCard(*view, visual);
        if (message == WM_LBUTTONDOWN && visual == view->revealed) {
            const int width = std::max(1, static_cast<int>(card.right - card.left) / 4);
            view->press = visual;
            view->pressX = x;
            view->sliding = false;
            view->pressAction = std::clamp(static_cast<int>((x - card.left) / width), 0, 3);
            SetCapture(window);
            return 0;
        }
        const RECT box = CheckBox(*view, visual);
        if (message == WM_LBUTTONDOWN && x >= box.left - Scale(*view, 6) && x <= box.right + Scale(*view, 6)) {
            view->revealed = -1;
            Toggle(*view, view->visible[static_cast<std::size_t>(visual)]);
        } else if (message == WM_LBUTTONDBLCLK) {
            view->revealed = -1;
            ShowVisualEditor(*view, visual);
        } else if (message == WM_LBUTTONDOWN) {
            view->press = visual;
            view->pressX = x;
            view->sliding = false;
            SetCapture(window);
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (!view) return 0;
        SetFocus(window);
        const RECT content = Content(*view);
        const int y = GET_Y_LPARAM(lParam);
        const int x = GET_X_LPARAM(lParam);
        if (y < content.top) return 0;
        const int visual = view->scroll + (y - content.top) / RowHeight(*view);
        if (visual < 0 || visual >= static_cast<int>(view->visible.size())) return 0;
        view->selected = visual;
        view->revealed = -1;
        InvalidateRect(window, nullptr, FALSE);
        POINT screen{x, y};
        ClientToScreen(window, &screen);
        const HMENU menu = CreatePopupMenu();
        if (!menu) return 0;
        constexpr UINT editId = 1;
        constexpr UINT moveId = 2;
        constexpr UINT dateId = 3;
        AppendMenuW(menu, MF_STRING, editId, L"编辑条目…");
        if (view->org) {
            AppendMenuW(menu, MF_STRING, moveId, L"移动到其他文件…");
            AppendMenuW(menu, MF_STRING, dateId, L"调整日期…");
        }
        const auto choice = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY,
            screen.x, screen.y, window, nullptr);
        DestroyMenu(menu);
        if (choice == editId) ShowVisualEditor(*view, visual);
        else if (choice == moveId) MoveItem(*view, visual);
        else if (choice == dateId) ShiftDate(*view, visual);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (view && view->press >= 0 && (wParam & MK_LBUTTON)) {
            const int moved = GET_X_LPARAM(lParam) - view->pressX;
            if (moved <= -Scale(*view, 28)) {
                view->revealed = view->press;
                view->sliding = true;
                view->pressAction = -1;
                InvalidateRect(window, nullptr, FALSE);
            } else if (moved >= Scale(*view, 28) && view->revealed == view->press) {
                view->revealed = -1;
                view->sliding = true;
                view->pressAction = -1;
                InvalidateRect(window, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (!view) return 0;
        if (GetCapture() == window) ReleaseCapture();
        if (view->pressAction >= 0 && !view->sliding && view->press >= 0)
            RunSwipe(*view, view->press, view->pressAction);
        view->press = -1;
        view->pressAction = -1;
        view->sliding = false;
        return 0;
    case WM_MOUSEWHEEL:
        if (!view) return 0;
        view->revealed = -1;
        view->scroll += GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -1 : 1;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (!view) return 0;
        if (wParam == VK_RETURN && !view->org) Add(*view);
        else if (wParam == VK_ESCAPE) {
            view->revealed = -1;
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        if (view) Paint(*view, dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_NCDESTROY:
        if (view) {
            view->window = nullptr;
            delete view;
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        }
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

HWND CreateView(const DeskFencesTodoHost* host, int x, int y, int width, int height) {
    if (!host || host->api != deskFencesTodoApi || !host->parent) return nullptr;
    static bool registered = false;
    if (!registered) {
        WNDCLASSW windowClass{};
        windowClass.style = CS_DBLCLKS;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpfnWndProc = Proc;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = viewClass;
        registered = RegisterClassW(&windowClass) != 0;
    }
    auto* view = new View;
    view->host = *host;
    view->layoutFile = host->layoutFile ? host->layoutFile : L"";
    view->host.layoutFile = view->layoutFile.c_str();
    const HWND window = CreateWindowExW(0, viewClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        x, y, width, height, host->parent, nullptr, GetModuleHandleW(nullptr), view);
    if (!window) delete view;
    return window;
}

void ResizeView(HWND view, int x, int y, int width, int height) {
    if (view) MoveWindow(view, x, y, width, height, TRUE);
}

void ThemeView(HWND window, const DeskFencesTodoHost* host) {
    auto* view = From(window);
    if (!view || !host) return;
    const auto context = view->host.context;
    view->host = *host;
    view->host.context = context;
    view->host.layoutFile = view->layoutFile.c_str();
    InvalidateRect(window, nullptr, FALSE);
}

void ReloadView(HWND window) {
    if (auto* view = From(window)) Reload(*view);
}

void DestroyView(HWND window) {
    if (window) DestroyWindow(window);
}

const DeskFencesTodoPlugin plugin{deskFencesTodoApi, CreateView, ResizeView, ThemeView, ReloadView, DestroyView};
}

extern "C" __declspec(dllexport) const DeskFencesTodoPlugin* DeskFencesTodoLoad() {
    return &plugin;
}
