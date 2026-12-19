#include "todo_plugin_api.h"

#include "org_tasks.h"
#include "plugin_store.h"
#include "text_match.h"
#include "todo_tasks.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <unordered_set>
#include <utility>
#include <string>
#include <vector>

namespace {
constexpr wchar_t viewClass[] = L"DeskFences.TodoPlugin";
constexpr int searchId = 11;
constexpr int clearId = 12;
constexpr int editId = 13;
constexpr int moveId = 14;
constexpr int dateId = 15;
constexpr int newId = 16;
constexpr int composeId = 17;
constexpr int deleteId = 18;
constexpr int multiId = 19;
constexpr int saveFilterId = 20;
constexpr int filterId = 21;
constexpr int helpId = 22;
constexpr int foldId = 23;
constexpr char filterStoreId[] = "todo-filters";
constexpr char chromeStoreId[] = "todo-chrome";
constexpr int maxSavedFilters = 24;
constexpr wchar_t searchCue[] = L"搜索  词 \"短语\"  -排除  a|b  level:2  parent:父标题  title:  tag:  file:";

struct View {
    DeskFencesTodoHost host;
    std::wstring layoutFile;
    HWND window = nullptr;
    HWND search = nullptr;
    HWND saveFilter = nullptr;
    HWND help = nullptr;
    HWND fold = nullptr;
    HWND compose = nullptr;
    // The search row, the buttons and the new-item row. Folded, the list uses that space.
    bool chromeOpen = true;
    HWND clear = nullptr;
    std::array<HWND, 7> actions{};
    std::vector<std::pair<std::wstring, std::wstring>> savedFilters;
    std::array<HWND, 4> filters{};
    HFONT buttonFont = nullptr;
    HFONT titleFont = nullptr;
    HFONT fileFont = nullptr;
    todo::Settings settings;
    std::vector<todo::Item> items;
    std::vector<std::size_t> visible;
    std::vector<int> depthOf;
    std::vector<char> branchOf;
    // Rows the user opened, by TreeKey. Children stay hidden until then.
    std::unordered_set<std::wstring> opened;
    std::vector<std::size_t> picked;
    todo::View filter = todo::View::All;
    bool org = false;
    bool multi = false;
    int hot = -1;
    int selected = -1;
    int scroll = 0;
    int revealed = -1;
    int press = -1;
    int pressX = 0;
    int pressY = 0;
    bool sliding = false;
    bool dragging = false;
    int dragOver = -1;
    int pressAction = -1;
    HWND titleHost = nullptr;
    HWND titleEdit = nullptr;
    HWND titleTarget = nullptr;
    bool titleAdds = false;
    std::wstring titleUndo;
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
    return view.settings.filter;
}

COLORREF Lift(COLORREF color, int red, int green, int blue) {
    return RGB(std::min(255, GetRValue(color) + red), std::min(255, GetGValue(color) + green),
        std::min(255, GetBValue(color) + blue));
}

COLORREF Mix(COLORREF from, COLORREF to, int percent) {
    const auto channel = [percent](int left, int right) {
        return (left * (100 - percent) + right * percent) / 100;
    };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
        channel(GetBValue(from), GetBValue(to)));
}

COLORREF FieldFill(const View& view, bool card) {
    return card ? Lift(view.host.body, 10, 12, 16) : Lift(view.host.body, 18, 22, 28);
}

COLORREF FieldEdge(const View& view) {
    return Lift(view.host.body, 28, 32, 40);
}

COLORREF AccentOf(const View& view) {
    const COLORREF color = view.host.accent;
    return GetRValue(color) + GetGValue(color) + GetBValue(color) < 48 ? RGB(88, 166, 240) : color;
}

void PaintField(const View& view, HWND field, HDC dc, bool card = false) {
    RECT rect{};
    GetClientRect(field, &rect);
    const COLORREF fill = FieldFill(view, card);
    SetDCBrushColor(dc, fill);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetTextColor(dc, view.host.ink);
    SetBkColor(dc, fill);
}

void Add(View& view);
void ApplyButtonFont(View& view);
void BeginFieldEdit(View& view, HWND field, bool adds);

void DrawNewRowMarks(const View& view, HDC dc, const RECT& rect) {
    const int saved = SaveDC(dc);
    const COLORREF accent = RGB(58, 126, 196);
    SetDCBrushColor(dc, accent);
    SetDCPenColor(dc, accent);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    Rectangle(dc, rect.left + Scale(view, 4), rect.top + Scale(view, 6),
              rect.left + Scale(view, 8), rect.bottom - Scale(view, 6));
    RECT box{rect.left + Scale(view, 16), rect.top + Scale(view, 7),
             rect.left + Scale(view, 32), rect.bottom - Scale(view, 7)};
    SetDCPenColor(dc, view.host.ink);
    SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
    RoundRect(dc, box.left, box.top, box.right, box.bottom, Scale(view, 4), Scale(view, 4));
    RestoreDC(dc, saved);
}

bool OnDesktop(const View& view) {
    return view.host.fence && GetParent(view.host.fence);
}

LRESULT CALLBACK ActionProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                            UINT_PTR, DWORD_PTR data) {
    auto* view = reinterpret_cast<View*>(data);
    if (message == WM_ERASEBKGND && view) {
        RECT rect{};
        GetClientRect(window, &rect);
        SetDCBrushColor(reinterpret_cast<HDC>(wParam), view->host.body);
        FillRect(reinterpret_cast<HDC>(wParam), &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return 1;
    }
    // A button click focuses itself. On the desktop that focus raises the icon view.
    if (view && OnDesktop(*view)) {
        if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
            SetCapture(window);
            return 0;
        }
        if (message == WM_LBUTTONUP) {
            RECT rect{};
            GetClientRect(window, &rect);
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (GetCapture() == window) ReleaseCapture();
            if (PtInRect(&rect, point))
                SendMessageW(GetParent(window), WM_COMMAND,
                    MAKEWPARAM(GetDlgCtrlID(window), BN_CLICKED), reinterpret_cast<LPARAM>(window));
            return 0;
        }
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

LRESULT CALLBACK FieldProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                           UINT_PTR, DWORD_PTR data) {
    auto* view = reinterpret_cast<View*>(data);
    if (view && OnDesktop(*view) &&
        (message == WM_MOUSEACTIVATE || message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)) {
        if (message != WM_MOUSEACTIVATE)
            BeginFieldEdit(*view, window, GetDlgCtrlID(window) == composeId);
        return message == WM_MOUSEACTIVATE ? MA_NOACTIVATE : 0;
    }
    if ((message == WM_KEYDOWN && wParam == VK_RETURN) ||
        (message == WM_CHAR && (wParam == L'\r' || wParam == L'\n'))) {
        if (view && GetDlgCtrlID(window) == composeId && message == WM_KEYDOWN) Add(*view);
        return 0;
    }
    if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC) {
        if (!view) return DefSubclassProc(window, message, wParam, lParam);
        const auto dc = reinterpret_cast<HDC>(wParam);
        PaintField(*view, window, dc, GetDlgCtrlID(window) == composeId);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    if (message == WM_NCPAINT && view) {
        const int id = GetDlgCtrlID(window);
        if (id == composeId || id == searchId) return 0;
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

std::vector<std::pair<std::wstring, std::wstring>> ReadFilters(const std::wstring& layoutFile) {
    std::vector<std::pair<std::wstring, std::wstring>> filters;
    if (layoutFile.empty()) return filters;
    const auto stored = plugins::Store(layoutFile).ReadText(filterStoreId);
    if (!stored) return filters;
    std::wstring_view text = *stored;
    while (!text.empty() && filters.size() < maxSavedFilters) {
        const auto end = text.find(L'\n');
        auto line = text.substr(0, end);
        if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
        text = end == text.npos ? std::wstring_view{} : text.substr(end + 1);
        const auto tab = line.find(L'\t');
        if (tab == 0 || tab == line.npos || tab + 1 >= line.size()) continue;
        auto name = std::wstring(line.substr(0, tab));
        auto query = std::wstring(line.substr(tab + 1));
        if (name.size() > 32 || query.size() > 240) continue;
        filters.emplace_back(std::move(name), std::move(query));
    }
    return filters;
}

bool WriteFilters(const View& view) {
    if (view.layoutFile.empty()) return false;
    std::wstring text;
    for (const auto& filter : view.savedFilters) {
        if (!text.empty()) text += L"\r\n";
        text += filter.first;
        text += L'\t';
        text += filter.second;
    }
    return plugins::Store(view.layoutFile).SaveText(filterStoreId, text);
}

void ReadChrome(View& view) {
    if (view.layoutFile.empty()) return;
    const auto stored = plugins::Store(view.layoutFile).ReadText(chromeStoreId);
    view.chromeOpen = !stored || stored->empty() || stored->front() != L'0';
}

void RememberChrome(const View& view) {
    if (view.layoutFile.empty()) return;
    plugins::Store(view.layoutFile).SaveText(chromeStoreId, view.chromeOpen ? L"1" : L"0");
}

void Load(View& view) {
    view.picked.clear();
    view.selected = -1;
    view.revealed = -1;
    view.scroll = 0;
    plugins::Store store(view.layoutFile);
    view.settings = {};
    if (const auto stored = store.ReadText("notes-config"))
        if (const auto parsed = todo::ParseSettings(*stored)) view.settings = *parsed;
    view.org = !view.settings.orgFolder.empty();
    view.savedFilters = ReadFilters(view.layoutFile);
    ApplyButtonFont(view);
    if (!view.org) {
        const auto stored = store.ReadNotes(plugins::bundledNotesId);
        view.items = stored ? todo::ParseLocal(*stored) : std::vector<todo::Item>{};
        Report(view, L"");
        return;
    }
    const auto result = orgtasks::ReadFolder(view.settings.orgFolder, view.settings.filter, view.settings.plainHeadlines);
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

struct Chrome {
    RECT fold{};
    RECT search{};
    RECT help{};
    RECT save{};
    RECT buttons{};
    RECT compose{};
    int content = 0;
    int clear = 0;
};

Chrome ChromeOf(const View& view) {
    RECT area{};
    GetClientRect(view.window, &area);
    const int width = std::max(0L, area.right);
    const int inset = Scale(view, 8);
    const int gap = Scale(view, 4);
    const int row = Scale(view, 28);
    const int right = std::max(inset, width - inset);
    Chrome chrome;
    if (!view.chromeOpen) {
        chrome.fold = {inset, inset, right, inset + row};
        chrome.clear = chrome.fold.bottom + gap;
        chrome.content = chrome.clear;
        return chrome;
    }
    chrome.fold = {inset, inset, inset + row, inset + row};
    const int left = static_cast<int>(chrome.fold.right) + gap;
    const int span = std::max(0, right - left);
    int saveWidth = Scale(view, 120);
    const int minSearch = Scale(view, 64);
    // The help button keeps its width between the search box and the save button. The save
    // button gives way first; the help button goes when the search box would be squeezed.
    int helpWidth = Scale(view, 28);
    if (span < minSearch + gap + helpWidth + gap) helpWidth = 0;
    const int between = helpWidth ? gap * 2 : gap;
    if (span < saveWidth + helpWidth + between + minSearch)
        saveWidth = std::max(0, span - helpWidth - between - minSearch);
    chrome.save = {right - saveWidth, inset, right, inset + row};
    chrome.help = {std::max(left, static_cast<int>(chrome.save.left) - (helpWidth ? helpWidth + gap : 0)), inset, 0,
                   inset + row};
    chrome.help.right = chrome.help.left + helpWidth;
    chrome.search = {left, inset, std::max(left, static_cast<int>(chrome.help.left) - gap), inset + row};
    const int buttonTop = chrome.search.bottom + gap;
    chrome.buttons = {inset, buttonTop, right, buttonTop + row};
    const int composeTop = chrome.buttons.bottom + gap;
    chrome.compose = {inset, composeTop, right, composeTop + Scale(view, 34)};
    chrome.clear = chrome.compose.bottom + gap;
    chrome.content = view.org ? chrome.clear : chrome.clear + row + gap;
    return chrome;
}

RECT Content(const View& view) {
    RECT area{};
    GetClientRect(view.window, &area);
    area.top = ChromeOf(view).content;
    return area;
}

HFONT RowFont(View& view, const std::wstring& face, bool bold) {
    if (face.empty()) return nullptr;
    return CreateFontW(-Scale(view, 14), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, face.c_str());
}

void ApplyButtonFont(View& view) {
    if (view.buttonFont) DeleteObject(view.buttonFont);
    if (view.titleFont) DeleteObject(view.titleFont);
    if (view.fileFont) DeleteObject(view.fileFont);
    view.buttonFont = nullptr;
    view.titleFont = nullptr;
    view.fileFont = nullptr;
    if (!view.settings.buttonFont.empty()) {
        view.buttonFont = CreateFontW(-Scale(view, 14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, view.settings.buttonFont.c_str());
    }
    view.titleFont = RowFont(view, view.settings.titleFont, view.settings.titleBold);
    const std::wstring fileFace = view.settings.fileFont.empty() ? todo::kDefaultFileFont : view.settings.fileFont;
    view.fileFont = RowFont(view, fileFace, view.settings.fileBold);
    const HFONT font = view.buttonFont ? view.buttonFont : view.host.font;
    if (view.saveFilter && font) SendMessageW(view.saveFilter, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    if (view.help && font) SendMessageW(view.help, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    if (view.fold && font) SendMessageW(view.fold, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    for (const auto button : view.actions)
        if (button && font) SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
}

int RowHeight(const View& view) {
    return Scale(view, 34);
}

RECT ChevronRect(const View& view, const RECT& card) {
    const int width = Scale(view, 22);
    return {card.right - width, card.top, card.right, card.bottom};
}

RECT ActionButtonRect(const View& view, const RECT& card, int index) {
    const int width = Scale(view, 40);
    const int gap = Scale(view, 3);
    const int inset = Scale(view, 4);
    const int right = card.right - Scale(view, 22) - gap - (3 - index) * (width + gap);
    return {right - width, card.top + inset, right, card.bottom - inset};
}

int ActionAt(const View& view, const RECT& card, int x, int y) {
    const POINT point{x, y};
    for (int index = 0; index < 4; ++index) {
        const RECT button = ActionButtonRect(view, card, index);
        if (PtInRect(&button, point)) return index;
    }
    return -1;
}

COLORREF PriorityColor(const todo::Item& item) {
    switch (towupper(item.priority)) {
    case L'A': return RGB(214, 69, 80);
    case L'B': return RGB(214, 146, 48);
    case L'C': return RGB(196, 168, 48);
    default: return item.mark == L'x' ? RGB(72, 150, 96) : RGB(58, 126, 196);
    }
}

std::wstring WindowText(HWND window) {
    const int length = window ? GetWindowTextLengthW(window) : 0;
    std::wstring text(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    text.resize(window ? static_cast<std::size_t>(std::max(0, GetWindowTextW(window, text.data(), length + 1))) : 0);
    return text;
}

std::wstring SearchQuery(const View& view) {
    std::wstring query = QueryText(view);
    const auto typed = WindowText(view.search);
    const auto extra = text::Trim(std::wstring_view(typed));
    if (extra.empty()) return query;
    if (!query.empty()) query += L' ';
    query.append(extra);
    return query;
}

void Collect(View& view) {
    view.visible.clear();
    view.depthOf.clear();
    view.branchOf.clear();
    const auto query = SearchQuery(view);
    const orgtasks::Matcher matcher(query);
    std::vector<std::size_t> order;
    for (std::size_t index = 0; index < view.items.size(); ++index) {
        if (!todo::Visible(view.items[index], view.filter)) continue;
        if (!query.empty() && !matcher.Matches(todo::ToOrg(view.items[index]))) continue;
        order.push_back(index);
    }
    const auto places = todo::PlaceTree(view.items, order);
    for (std::size_t index = 0; index < places.size(); ++index) {
        bool shown = true;
        for (int at = places[index].parent; at >= 0; at = places[static_cast<std::size_t>(at)].parent) {
            const auto elder = order[static_cast<std::size_t>(at)];
            if (!view.opened.contains(todo::TreeKey(view.items[elder]))) {
                shown = false;
                break;
            }
        }
        if (!shown) continue;
        view.visible.push_back(order[index]);
        view.depthOf.push_back(places[index].depth);
        view.branchOf.push_back(places[index].branch ? 1 : 0);
    }
}

bool Picked(const View& view, std::size_t index) {
    return std::find(view.picked.begin(), view.picked.end(), index) != view.picked.end();
}

void SelectOnly(View& view, int visual) {
    view.selected = visual;
    view.picked.clear();
    if (visual >= 0 && visual < static_cast<int>(view.visible.size()))
        view.picked.push_back(view.visible[static_cast<std::size_t>(visual)]);
}

void TogglePick(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    const auto index = view.visible[static_cast<std::size_t>(visual)];
    const auto found = std::find(view.picked.begin(), view.picked.end(), index);
    if (found == view.picked.end()) view.picked.push_back(index);
    else view.picked.erase(found);
    view.selected = Picked(view, index) ? visual : -1;
}

std::vector<std::size_t> Targets(View& view) {
    Collect(view);
    std::vector<std::size_t> indexes;
    for (const auto index : view.picked) {
        if (index >= view.items.size()) continue;
        if (std::find(view.visible.begin(), view.visible.end(), index) == view.visible.end()) continue;
        indexes.push_back(index);
    }
    return indexes;
}

int VisualOf(const View& view, std::size_t index) {
    for (int visual = 0; visual < static_cast<int>(view.visible.size()); ++visual)
        if (view.visible[static_cast<std::size_t>(visual)] == index) return visual;
    return -1;
}

RECT CheckBox(const View& view, int visual);
RECT TwistyRect(const View& view, int visual, const RECT& card);
RECT LevelRect(const View& view, const RECT& box);

int RowDepth(const View& view, int visual) {
    if (visual < 0 || static_cast<std::size_t>(visual) >= view.depthOf.size()) return 0;
    return view.depthOf[static_cast<std::size_t>(visual)];
}

// A vertical bar in the indent, like an Org guide. It lines up with the parent's + and runs
// through every row still under that parent, including the gap between cards.
void DrawTreeGuides(const View& view, HDC dc, const RECT& content, const RECT& card,
                    int visual, int row, int rowHeight) {
    const int depth = RowDepth(view, visual);
    const int next = RowDepth(view, visual + 1);
    if (depth == 0 && next <= depth) return;
    const int slotTop = content.top + row * rowHeight;
    const int slotBottom = slotTop + rowHeight;
    const COLORREF guide = Mix(view.host.ink, view.host.body, 46);
    SetDCBrushColor(dc, guide);
    SetDCPenColor(dc, guide);
    const int thick = std::max(1, Scale(view, 2));
    const int mid = (card.top + card.bottom) / 2;
    const auto line = [&](int level, int top, int bottom) {
        if (bottom <= top) return;
        // Centered on that level's +/-, so the bar drops out of the parent mark to its children.
        const int x = card.left + Scale(view, 12) + level * Scale(view, 20) + Scale(view, 7);
        Rectangle(dc, x, top, x + thick, bottom);
    };
    for (int level = 0; level < depth; ++level)
        line(level, slotTop, next > level ? slotBottom : mid);
    if (next > depth) line(depth, mid + Scale(view, 8), slotBottom);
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
    const Chrome chrome = ChromeOf(view);
    if (view.chromeOpen) {
        const RECT search = chrome.search;
        SetDCBrushColor(dc, FieldFill(view, false));
        SetDCPenColor(dc, FieldEdge(view));
        RoundRect(dc, search.left, search.top, search.right, search.bottom, Scale(view, 8), Scale(view, 8));
        const RECT compose = chrome.compose;
        SetDCBrushColor(dc, FieldFill(view, true));
        SetDCPenColor(dc, FieldEdge(view));
        RoundRect(dc, compose.left, compose.top, compose.right, compose.bottom, Scale(view, 8), Scale(view, 8));
        DrawNewRowMarks(view, dc, compose);
    }
    const RECT content = Content(view);
    Collect(view);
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
        const bool chosen = Picked(view, view.visible[static_cast<std::size_t>(visual)]);
        const COLORREF cardFill = chosen ? Mix(FieldFill(view, true), AccentOf(view), 34) : FieldFill(view, true);
        const COLORREF cardEdge = chosen ? AccentOf(view) : FieldEdge(view);
        SetDCBrushColor(dc, cardFill);
        SetDCPenColor(dc, cardEdge);
        RoundRect(dc, card.left, card.top, card.right, card.bottom, Scale(view, 8), Scale(view, 8));
        SetDCBrushColor(dc, accent);
        SetDCPenColor(dc, accent);
        const int bar = chosen ? Scale(view, 6) : Scale(view, 4);
        Rectangle(dc, card.left + Scale(view, 4), card.top + Scale(view, 6),
                  card.left + Scale(view, 4) + bar, card.bottom - Scale(view, 6));
        DrawTreeGuides(view, dc, content, card, visual, row, rowHeight);
        const RECT box = CheckBox(view, visual);
        SetDCPenColor(dc, ink);
        SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        SetTextColor(dc, ink);
        if (!item.plain) {
            RoundRect(dc, box.left, box.top, box.right, box.bottom, Scale(view, 4), Scale(view, 4));
            if (done) {
                RECT tick = box;
                DrawTextW(dc, L"\x2713", -1, &tick, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        }
        const RECT twisty = TwistyRect(view, visual, card);
        if (twisty.right > twisty.left) {
            RECT mark = twisty;
            const auto key = todo::TreeKey(item);
            DrawTextW(dc, view.opened.contains(key) ? L"-" : L"+", -1, &mark,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        const RECT level = LevelRect(view, box);
        if (view.org) {
            const COLORREF muted = RGB((GetRValue(ink) + GetRValue(view.host.body)) / 2,
                (GetGValue(ink) + GetGValue(view.host.body)) / 2,
                (GetBValue(ink) + GetBValue(view.host.body)) / 2);
            SetTextColor(dc, muted);
            RECT levelText = level;
            const auto levelName = L"H" + std::to_wstring(item.level);
            DrawTextW(dc, levelName.c_str(), -1, &levelText,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SetTextColor(dc, ink);
        }
        const RECT chevron = ChevronRect(view, card);
        const bool open = visual == view.revealed;
        const int textLeft = view.org ? static_cast<int>(level.right) : static_cast<int>(box.right) + Scale(view, 8);
        const int labelRight = (open ? ActionButtonRect(view, card, 0).left : chevron.left) - Scale(view, 4);
        const int labelEnd = std::max(textLeft, labelRight);
        RECT label{textLeft, card.top, labelEnd, card.bottom};
        const bool dropped = visual == view.dragOver && view.dragging;
        if (dropped) {
            SetDCPenColor(dc, AccentOf(view));
            SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
            RoundRect(dc, card.left + Scale(view, 1), card.top + Scale(view, 1),
                card.right - Scale(view, 1), card.bottom - Scale(view, 1), Scale(view, 8), Scale(view, 8));
        }
        const HFONT titleFont = view.titleFont ? view.titleFont : view.host.font;
        const HFONT fileFont = view.fileFont ? view.fileFont : view.host.font;
        const COLORREF titleInk = view.settings.hasTitleColor && !done ? view.settings.titleColor : ink;
        const COLORREF fileInk = view.settings.hasFileColor ? view.settings.fileColor : todo::DefaultFileColor();
        if (titleFont) SelectObject(dc, titleFont);
        SetTextColor(dc, titleInk);
        RECT measured = label;
        DrawTextW(dc, item.text.c_str(), -1, &measured, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
        const int titleWidth = std::max(0L, measured.right - measured.left);
        RECT title = label;
        if (!item.file.empty() && titleWidth < label.right - label.left)
            title.right = std::min(label.right, label.left + titleWidth);
        DrawTextW(dc, item.text.c_str(), -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        RECT fileText = label;
        if (!item.file.empty() && title.right < label.right) {
            if (fileFont) SelectObject(dc, fileFont);
            SetTextColor(dc, fileInk);
            const auto fileLabel = L"  \u00b7  " + item.file;
            fileText.left = title.right;
            DrawTextW(dc, fileLabel.c_str(), -1, &fileText,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (open) {
            constexpr const wchar_t* labels[]{L"\u7f16\u8f91", L"\u79fb\u52a8", L"\u65e5\u671f", L"\u5220\u9664"};
            const COLORREF colors[]{RGB(37, 99, 168), RGB(122, 74, 166), RGB(154, 112, 42), RGB(176, 58, 74)};
            for (int action = 0; action < 4; ++action) {
                RECT button = ActionButtonRect(view, card, action);
                if (button.left < textLeft) continue;
                SetDCBrushColor(dc, colors[action]);
                SetDCPenColor(dc, colors[action]);
                RoundRect(dc, button.left, button.top, button.right, button.bottom, Scale(view, 6), Scale(view, 6));
                SetTextColor(dc, RGB(255, 255, 255));
                DrawTextW(dc, labels[action], -1, &button, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
        SetTextColor(dc, chosen ? AccentOf(view) : ink);
        RECT arrow = chevron;
        DrawTextW(dc, open ? L">" : L"<", -1, &arrow, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (done && label.right > label.left) {
            const int y = (label.top + label.bottom) / 2;
            const int end = static_cast<int>(item.file.empty() ? title.right : fileText.right);
            const int strike = end < static_cast<int>(label.right) ? end : static_cast<int>(label.right);
            if (titleFont) SelectObject(dc, titleFont);
            SetDCPenColor(dc, ink);
            MoveToEx(dc, label.left, y, nullptr);
            LineTo(dc, strike > static_cast<int>(label.left) ? strike : static_cast<int>(label.left), y);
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

int RowIndent(const View& view, int visual) {
    return RowDepth(view, visual) * Scale(view, 20);
}

bool RowBranch(const View& view, int visual) {
    return visual >= 0 && static_cast<std::size_t>(visual) < view.branchOf.size() &&
        view.branchOf[static_cast<std::size_t>(visual)];
}

int RowHead(const View& view, const RECT& card, int visual) {
    return static_cast<int>(card.left) + Scale(view, 12) + RowIndent(view, visual);
}

RECT TwistyRect(const View& view, int visual, const RECT& card) {
    if (!RowBranch(view, visual)) return {};
    const int left = RowHead(view, card, visual);
    return {left, card.top, left + Scale(view, 16), card.bottom};
}

RECT CheckBox(const View& view, int visual) {
    const RECT card = RowCard(view, visual);
    int left = RowHead(view, card, visual);
    if (RowBranch(view, visual)) left += Scale(view, 16);
    return {left, card.top + Scale(view, 8), left + Scale(view, 16), card.bottom - Scale(view, 8)};
}

RECT LevelRect(const View& view, const RECT& box) {
    if (!view.org) return {box.right, box.top, box.right, box.bottom};
    const int left = box.right + Scale(view, 6);
    return {left, box.top, left + Scale(view, 28), box.bottom};
}

orgtasks::Edit EditFrom(const todo::Item& item) {
    orgtasks::Edit edit;
    edit.title = item.text;
    edit.plain = item.plain;
    edit.status = item.plain ? L"" : item.status.empty() ? (item.mark == L'x' ? L"DONE" : L"TODO") : item.status;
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

bool SameFile(const std::filesystem::path& left, const std::filesystem::path& right) {
    if (left.empty() || right.empty()) return false;
    std::error_code error;
    if (std::filesystem::equivalent(left, right, error)) return true;
    return left == right;
}

void FillParentChoices(HWND list, const std::filesystem::path& folder, const std::filesystem::path& file,
                       std::uint64_t skipAnchor = 0) {
    if (!list) return;
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    const auto top = SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"顶层（H1）"));
    if (top >= 0) SendMessageW(list, CB_SETITEMDATA, static_cast<WPARAM>(top), 0);
    const auto skipLine = static_cast<std::uint32_t>(skipAnchor);
    int skipBelow = 0;
    for (const auto& headline : orgtasks::Headlines(folder, file)) {
        if (skipBelow) {
            if (headline.level > skipBelow) continue;
            skipBelow = 0;
        }
        if (skipLine && static_cast<std::uint32_t>(headline.anchor) == skipLine) {
            skipBelow = headline.level;
            continue;
        }
        std::wstring label(static_cast<std::size_t>(std::max(0, headline.level - 1)), L'　');
        label += L"H";
        label += std::to_wstring(headline.level);
        label += L" · ";
        label += headline.title;
        const auto index = SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (index >= 0)
            SendMessageW(list, CB_SETITEMDATA, static_cast<WPARAM>(index), static_cast<LPARAM>(headline.anchor));
    }
    SendMessageW(list, CB_SETCURSEL, 0, 0);
}

std::uint64_t ChosenParent(HWND dialog, int id) {
    const HWND list = GetDlgItem(dialog, id);
    if (!list) return 0;
    const auto selected = SendMessageW(list, CB_GETCURSEL, 0, 0);
    if (selected <= 0) return 0;
    const auto data = SendMessageW(list, CB_GETITEMDATA, static_cast<WPARAM>(selected), 0);
    return data == CB_ERR ? 0 : static_cast<std::uint64_t>(data);
}

std::wstring ListText(HWND list, int index) {
    const auto length = SendMessageW(list, CB_GETLBTEXTLEN, index, 0);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    SendMessageW(list, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<std::size_t>(length));
    return text;
}

void SelectParent(HWND list, std::wstring_view key) {
    if (!list) return;
    int level = 0;
    std::wstring title;
    if (todo::ParsePlaceParent(key, level, title)) {
        const auto count = static_cast<int>(SendMessageW(list, CB_GETCOUNT, 0, 0));
        for (int index = 1; index < count; ++index) {
            int found = 0;
            std::wstring foundTitle;
            if (todo::ParentFromLabel(ListText(list, index), found, foundTitle) &&
                found == level && foundTitle == title) {
                SendMessageW(list, CB_SETCURSEL, index, 0);
                return;
            }
        }
    }
    SendMessageW(list, CB_SETCURSEL, 0, 0);
}

std::wstring ChosenParentKey(HWND dialog, int id) {
    const HWND list = GetDlgItem(dialog, id);
    if (!list) return {};
    const auto selected = static_cast<int>(SendMessageW(list, CB_GETCURSEL, 0, 0));
    if (selected <= 0) return {};
    int level = 0;
    std::wstring title;
    if (!todo::ParentFromLabel(ListText(list, selected), level, title)) return {};
    return todo::PlaceParentKey(level, title);
}

std::filesystem::path PlacePath(const std::filesystem::path& folder, std::wstring_view file) {
    if (file.empty() || !todo::ValidPlaceFile(file)) return folder / L"inbox.org";
    return folder / file;
}

void FillFileChoices(HWND list, const std::filesystem::path& folder, const std::filesystem::path& selected) {
    if (!list) return;
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    const auto files = orgtasks::OrgFiles(folder);
    int chosen = -1;
    int inbox = 0;
    for (int index = 0; index < static_cast<int>(files.size()); ++index) {
        const auto& name = files[static_cast<std::size_t>(index)];
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        if (name == L"inbox.org") inbox = index;
        if (SameFile(folder / name, selected)) chosen = index;
    }
    if (!files.empty()) SendMessageW(list, CB_SETCURSEL, chosen < 0 ? inbox : chosen, 0);
}

std::filesystem::path ChosenPlaceFile(HWND dialog, int id, const std::filesystem::path& folder) {
    const HWND list = GetDlgItem(dialog, id);
    const auto selected = list ? static_cast<int>(SendMessageW(list, CB_GETCURSEL, 0, 0)) : -1;
    if (selected < 0) return folder / L"inbox.org";
    const auto name = ListText(list, selected);
    return PlacePath(folder, name);
}

std::uint64_t ParentAnchor(const std::filesystem::path& folder, const std::filesystem::path& file,
                           std::wstring_view key) {
    int level = 0;
    std::wstring title;
    if (!todo::ParsePlaceParent(key, level, title)) return 0;
    for (const auto& headline : orgtasks::Headlines(folder, file))
        if (headline.level == level && headline.title == title) return headline.anchor;
    return 0;
}

void RememberPlace(View& view, const std::filesystem::path& file, std::wstring parentKey) {
    if (!view.org || view.layoutFile.empty()) return;
    plugins::Store store(view.layoutFile);
    const auto stored = store.ReadText("notes-config");
    if (!stored) return;
    auto settings = todo::ParseSettings(*stored);
    if (!settings) return;
    std::error_code error;
    const auto relative = std::filesystem::relative(file, view.settings.orgFolder, error);
    std::wstring fileKey;
    if (!error && !relative.empty() && !relative.is_absolute()) {
        bool escapes = false;
        for (const auto& part : relative) if (part == L"." || part == L"..") escapes = true;
        if (!escapes) fileKey = relative.wstring();
    }
    if (!todo::ValidPlaceFile(fileKey)) return;
    auto folded = fileKey;
    for (auto& character : folded) character = static_cast<wchar_t>(towlower(character));
    if (folded == L"inbox.org") fileKey.clear();
    if (!parentKey.empty()) {
        int level = 0;
        std::wstring title;
        if (!todo::ParsePlaceParent(parentKey, level, title)) parentKey.clear();
    }
    settings->lastFile = std::move(fileKey);
    settings->lastParent = std::move(parentKey);
    if (!store.SaveText("notes-config", todo::SerializeSettings(*settings))) return;
    view.settings.lastFile = settings->lastFile;
    view.settings.lastParent = settings->lastParent;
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

struct ImagePreview {
    std::wstring link;
    std::filesystem::path file;
    HBITMAP bitmap = nullptr;
    HWND button = nullptr;
};

struct EditorState {
    View* view = nullptr;
    std::size_t index = 0;
    HFONT font = nullptr;
    std::wstring originalBody;
    bool checkbox = false;
    bool creating = false;
    std::filesystem::path createFile;
    std::wstring createParent;
    std::vector<ImagePreview> previews;
    std::vector<std::wstring> shownLinks;
    std::vector<std::filesystem::path> retiring;
    RECT bodySlot{};
    bool bodySlotKnown = false;
    bool previewGuard = false;
};

// Resolves the folder new images are copied into. Settings.imageFolder wins when
// set; otherwise the .org file's own directory so [[file:a.png]] stays relative.
std::filesystem::path ImageFolderFor(const EditorState& state) {
    if (!state.view->settings.imageFolder.empty()) return state.view->settings.imageFolder;
    const auto& item = state.view->items[state.index];
    if (!item.path.empty()) return item.path.parent_path();
    return state.view->settings.orgFolder;
}

void RefreshImagePreviews(HWND dialog, EditorState& state);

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
        SetDlgItemTextW(dialog, 4113, (L"已插入 " + std::to_wstring(links.size()) + L" 张图片，显示在正文下方。点 × 可去掉，写回时图片会进回收站。").c_str());
        RefreshImagePreviews(dialog, state);
    }
}

bool LaunchExternal(const std::wstring& command, const std::filesystem::path& directory) {
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, MAX_PATH)) return false;
    const std::wstring program = std::wstring(system) + L"\\cmd.exe";
    std::wstring line = L"\"" + program + L"\" /d /c " + command;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    const wchar_t* folder = directory.empty() ? nullptr : directory.c_str();
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, folder, &startup, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool OpenLocation(HWND dialog, EditorState& state) {
    if (state.creating) {
        SetDlgItemTextW(dialog, 4113, L"先保存，才能从这条跳到文件。");
        return false;
    }
    const auto& item = state.view->items[state.index];
    const auto line = static_cast<unsigned>(item.anchor);
    if (item.path.empty() || !line) {
        SetDlgItemTextW(dialog, 4113, L"这条没有文件位置，不能外部打开。");
        return false;
    }
    return true;
}

void OpenExternal(HWND dialog, EditorState& state) {
    if (!OpenLocation(dialog, state)) return;
    const auto& item = state.view->items[state.index];
    const auto line = static_cast<unsigned>(item.anchor);
    const auto quoted = L"\"" + item.path.wstring() + L"\"";
    std::vector<wchar_t> target(quoted.begin(), quoted.end());
    target.push_back(L'\0');
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(dialog, L"open", target.data(), nullptr,
            item.path.parent_path().c_str(), SW_SHOWNORMAL)) <= 32) {
        SetDlgItemTextW(dialog, 4113, L"系统没有打开这个文件。");
        return;
    }
    SetDlgItemTextW(dialog, 4113, (L"已打开 " + item.file + L":" + std::to_wstring(line)).c_str());
}

void OpenCommand(HWND dialog, EditorState& state) {
    if (!OpenLocation(dialog, state)) return;
    const auto& command = state.view->settings.externalCommand;
    if (command.empty()) {
        SetDlgItemTextW(dialog, 4113, L"待办设置里还没有填写打开程序。");
        return;
    }
    const auto& item = state.view->items[state.index];
    const auto line = static_cast<unsigned>(item.anchor);
    const auto expanded = todo::ExpandExternalCommand(command, item.path, line);
    if (!LaunchExternal(expanded, item.path.parent_path())) {
        SetDlgItemTextW(dialog, 4113, L"无法启动待办设置里的打开程序。请确认程序在 PATH 中。");
        return;
    }
    SetDlgItemTextW(dialog, 4113, (L"已用打开程序打开 " + item.file + L":" + std::to_wstring(line)).c_str());
}

bool CreateItem(View& view, const orgtasks::Edit& edit, const std::filesystem::path& file,
               std::uint64_t parent, std::wstring parentKey) {
    if (!view.org) {
        todo::Item item;
        item.text = edit.title;
        item.mark = text::EqualFolded(edit.status, L"DONE") ? L'x' : L' ';
        item.priority = edit.priority;
        item.tags = edit.tags;
        item.scheduled = edit.scheduled;
        item.deadline = edit.deadline;
        item.status = edit.status.empty() ? L"TODO" : edit.status;
        if (edit.body) item.body = *edit.body;
        view.items.insert(view.items.begin(), std::move(item));
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return true;
    }
    const auto result = orgtasks::AddEntry(view.settings.orgFolder, file, edit, parent);
    Report(view, result == orgtasks::Result::Ok ? L"" : L"Org 新增失败");
    if (result != orgtasks::Result::Ok) return false;
    if (!parent) parentKey.clear();
    RememberPlace(view, file, std::move(parentKey));
    Reload(view);
    return true;
}

constexpr wchar_t previewClass[] = L"DeskFences.TodoImage";
constexpr int previewBase = 4300;
constexpr int previewLimit = 64;
constexpr int previewOpen = 1;
constexpr int previewDelete = 2;

struct ReleaseCom {
    void operator()(IUnknown* item) const { if (item) item->Release(); }
};
template<class T>
using ComPtr = std::unique_ptr<T, ReleaseCom>;

int PreviewPx(const EditorState& state, int value) {
    const int dpi = state.view && state.view->host.dpi > 0 ? state.view->host.dpi : 96;
    return MulDiv(value, dpi, 96);
}

std::wstring BodyText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    text.resize(static_cast<std::size_t>(std::max(0, GetWindowTextW(control, text.data(), length + 1))));
    return text;
}

std::filesystem::path ResolveImage(const EditorState& state, const std::wstring& link) {
    const std::filesystem::path relative(link);
    if (relative.empty()) return {};
    std::error_code error;
    if (relative.is_absolute()) return relative;
    std::vector<std::filesystem::path> roots;
    if (!state.creating && state.view && state.index < state.view->items.size()) {
        const auto& path = state.view->items[state.index].path;
        if (!path.empty()) roots.push_back(path.parent_path());
    }
    if (state.view && !state.view->settings.imageFolder.empty()) roots.push_back(state.view->settings.imageFolder);
    for (const auto& root : roots) {
        error.clear();
        const auto full = (root / relative).lexically_normal();
        if (std::filesystem::is_regular_file(full, error) && !error) return full;
        error.clear();
        const auto named = root / relative.filename();
        if (named != full && std::filesystem::is_regular_file(named, error) && !error) return named;
    }
    return roots.empty() ? relative : (roots.front() / relative).lexically_normal();
}

HBITMAP LoadThumbnail(const std::filesystem::path& file, int edge, COLORREF background) {
    if (edge < 8 || file.empty()) return nullptr;
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return nullptr;
    IWICImagingFactory* created = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&created))))
        return nullptr;
    ComPtr<IWICImagingFactory> factory(created);
    IWICBitmapDecoder* decoderRaw = nullptr;
    if (FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoderRaw))) return nullptr;
    ComPtr<IWICBitmapDecoder> decoder(decoderRaw);
    IWICBitmapFrameDecode* frameRaw = nullptr;
    if (FAILED(decoder->GetFrame(0, &frameRaw))) return nullptr;
    ComPtr<IWICBitmapFrameDecode> frame(frameRaw);
    UINT width = 0;
    UINT height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height) return nullptr;
    if (static_cast<unsigned long long>(width) * height > 64ull * 1024ull * 1024ull) return nullptr;
    const int inner = std::max(1, edge - 4);
    const double ratio = std::min(1.0, std::min(static_cast<double>(inner) / width,
                                                static_cast<double>(inner) / height));
    const UINT targetWidth = static_cast<UINT>(std::max(1, static_cast<int>(width * ratio)));
    const UINT targetHeight = static_cast<UINT>(std::max(1, static_cast<int>(height * ratio)));
    IWICBitmapScaler* scalerRaw = nullptr;
    if (FAILED(factory->CreateBitmapScaler(&scalerRaw))) return nullptr;
    ComPtr<IWICBitmapScaler> scaler(scalerRaw);
    if (FAILED(scaler->Initialize(frame.get(), targetWidth, targetHeight, WICBitmapInterpolationModeFant))) return nullptr;
    IWICFormatConverter* converterRaw = nullptr;
    if (FAILED(factory->CreateFormatConverter(&converterRaw))) return nullptr;
    ComPtr<IWICFormatConverter> converter(converterRaw);
    if (FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
            nullptr, 0.0, WICBitmapPaletteTypeCustom))) return nullptr;
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(targetWidth) * targetHeight);
    if (FAILED(converter->CopyPixels(nullptr, targetWidth * sizeof(std::uint32_t),
            static_cast<UINT>(pixels.size() * sizeof(std::uint32_t)),
            reinterpret_cast<BYTE*>(pixels.data())))) return nullptr;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = edge;
    info.bmiHeader.biHeight = -edge;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        return nullptr;
    }
    const auto backgroundRed = GetRValue(background);
    const auto backgroundGreen = GetGValue(background);
    const auto backgroundBlue = GetBValue(background);
    auto* destination = static_cast<std::uint32_t*>(bits);
    const auto fill = (255u << 24) | (static_cast<unsigned>(backgroundRed) << 16) |
        (static_cast<unsigned>(backgroundGreen) << 8) | backgroundBlue;
    std::fill(destination, destination + static_cast<std::size_t>(edge) * edge, fill);
    const int originX = (edge - static_cast<int>(targetWidth)) / 2;
    const int originY = (edge - static_cast<int>(targetHeight)) / 2;
    for (UINT y = 0; y < targetHeight; ++y) {
        for (UINT x = 0; x < targetWidth; ++x) {
            const auto pixel = pixels[static_cast<std::size_t>(y) * targetWidth + x];
            const unsigned alpha = pixel >> 24;
            const auto mix = [alpha](unsigned value, unsigned base) {
                return (value * alpha + base * (255 - alpha) + 127) / 255;
            };
            destination[static_cast<std::size_t>(originY + static_cast<int>(y)) * edge + originX + x] =
                (255u << 24) |
                (mix((pixel >> 16) & 255, backgroundRed) << 16) |
                (mix((pixel >> 8) & 255, backgroundGreen) << 8) |
                mix(pixel & 255, backgroundBlue);
        }
    }
    return bitmap;
}

void PaintPreview(HWND window, HDC dc) {
    RECT rect{};
    GetClientRect(window, &rect);
    auto* state = reinterpret_cast<EditorState*>(GetWindowLongPtrW(GetParent(window), DWLP_USER));
    const auto index = static_cast<std::size_t>(GetWindowLongPtrW(window, GWLP_USERDATA));
    const COLORREF background = state && state->view ? state->view->host.body : RGB(32, 36, 48);
    const COLORREF ink = state && state->view ? state->view->host.ink : RGB(235, 238, 244);
    const COLORREF accent = state && state->view ? state->view->host.accent : RGB(100, 170, 235);
    SetDCBrushColor(dc, background);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const int side = std::max(1L, rect.bottom - rect.top);
    const bool closer = rect.right - rect.left > side + 4;
    RECT image{0, 0, closer ? side : rect.right, rect.bottom};
    const ImagePreview* preview = state && index < state->previews.size() ? &state->previews[index] : nullptr;
    if (preview && preview->bitmap) {
        BITMAP info{};
        if (GetObject(preview->bitmap, sizeof(info), &info) == sizeof(info) && info.bmWidth > 0 && info.bmHeight > 0) {
            const HDC memory = CreateCompatibleDC(dc);
            const auto previous = SelectObject(memory, preview->bitmap);
            const int x = static_cast<int>(image.left + std::max(0L, (image.right - image.left - info.bmWidth) / 2));
            const int y = static_cast<int>(image.top + std::max(0L, (image.bottom - image.top - info.bmHeight) / 2));
            BitBlt(dc, x, y, info.bmWidth, info.bmHeight, memory, 0, 0, SRCCOPY);
            SelectObject(memory, previous);
            DeleteDC(memory);
        }
    } else {
        std::wstring name = L"图片";
        if (preview) {
            name = preview->file.filename().wstring();
            if (name.empty()) name = preview->link;
        }
        const int saved = SaveDC(dc);
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)));
        SetTextColor(dc, ink);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, name.c_str(), -1, &image, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        RestoreDC(dc, saved);
    }
    if (closer) {
        RECT mark{side, 0, rect.right, rect.bottom};
        const int saved = SaveDC(dc);
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)));
        SetTextColor(dc, ink);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, L"×", -1, &mark, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        RestoreDC(dc, saved);
    }
    SetDCBrushColor(dc, accent);
    FrameRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (GetFocus() == window) DrawFocusRect(dc, &rect);
}

LRESULT CALLBACK PreviewProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* created = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created->lpCreateParams));
        return DefWindowProcW(window, message, wParam, lParam);
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(window, &paint);
        PaintPreview(window, dc);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS) {
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_LBUTTONDOWN) {
        SetFocus(window);
        SetCapture(window);
        return 0;
    }
    const auto post = [&](int action) {
        PostMessageW(GetParent(window), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(window), action),
            reinterpret_cast<LPARAM>(window));
    };
    if (message == WM_LBUTTONUP) {
        if (GetCapture() == window) ReleaseCapture();
        RECT rect{};
        GetClientRect(window, &rect);
        const int side = std::max(1L, rect.bottom - rect.top);
        const int x = GET_X_LPARAM(lParam);
        const bool remove = rect.right - rect.left > side + 4 && x >= side;
        if (x >= 0 && x < rect.right && GET_Y_LPARAM(lParam) >= 0 && GET_Y_LPARAM(lParam) < rect.bottom)
            post(remove ? previewDelete : previewOpen);
        return 0;
    }
    if (message == WM_KEYDOWN && (wParam == VK_DELETE || wParam == VK_BACK)) {
        post(previewDelete);
        return 0;
    }
    if (message == WM_KEYDOWN && wParam == VK_SPACE) {
        post(previewOpen);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void EnsurePreviewClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = PreviewProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_HAND);
    windowClass.lpszClassName = previewClass;
    registered = RegisterClassW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void ReleasePreviews(EditorState& state) {
    for (auto& preview : state.previews) {
        if (preview.button) DestroyWindow(preview.button);
        if (preview.bitmap) DeleteObject(preview.bitmap);
        preview.button = nullptr;
        preview.bitmap = nullptr;
    }
    state.previews.clear();
}

void RefreshImagePreviews(HWND dialog, EditorState& state) {
    const HWND body = GetDlgItem(dialog, 4115);
    if (!body || !state.view) return;
    if (!state.bodySlotKnown) {
        GetWindowRect(body, &state.bodySlot);
        MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&state.bodySlot), 2);
        state.bodySlotKnown = state.bodySlot.right > state.bodySlot.left && state.bodySlot.bottom > state.bodySlot.top;
    }
    const auto links = todo::ImageLinks(BodyText(body));
    std::vector<std::wstring> names;
    names.reserve(links.size());
    for (const auto& link : links) names.push_back(link.link);
    if (state.bodySlotKnown && names == state.shownLinks) return;
    state.shownLinks = std::move(names);
    ReleasePreviews(state);
    if (!state.bodySlotKnown) return;
    const RECT slot = state.bodySlot;
    const int width = slot.right - slot.left;
    const int height = slot.bottom - slot.top;
    const bool canDelete = !state.checkbox;
    int strip = 0;
    if (!links.empty() && width >= 48 && height >= 48)
        strip = std::min(height / 2, std::max(PreviewPx(state, 44), height / 3));
    SetWindowPos(body, nullptr, slot.left, slot.top, width, std::max(1, height - strip),
        SWP_NOZORDER | SWP_NOACTIVATE);
    if (!strip || links.empty()) return;
    EnsurePreviewClass();
    const int gap = std::max(4, PreviewPx(state, 4));
    const int close = canDelete ? std::max(16, PreviewPx(state, 18)) : 0;
    const int side = std::max(1, strip - gap);
    const int cell = std::max(1, side + close + gap);
    const int visible = std::min(static_cast<int>(links.size()), std::max(1, (width - gap) / cell));
    int x = slot.left;
    const int y = slot.bottom - strip;
    const auto font = SendMessageW(dialog, WM_GETFONT, 0, 0);
    for (int index = 0; index < visible; ++index) {
        ImagePreview preview;
        preview.link = links[static_cast<std::size_t>(index)].link;
        preview.file = ResolveImage(state, preview.link);
        preview.bitmap = LoadThumbnail(preview.file, side, state.view->host.body);
        preview.button = CreateWindowExW(0, previewClass, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            x, y, side + close, side, dialog,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(previewBase + index)), GetModuleHandleW(nullptr),
            reinterpret_cast<void*>(static_cast<INT_PTR>(index)));
        if (preview.button && font)
            SendMessageW(preview.button, WM_SETFONT, static_cast<WPARAM>(font), FALSE);
        state.previews.push_back(std::move(preview));
        x += cell;
    }
}

bool SamePicture(const std::filesystem::path& left, const std::filesystem::path& right) {
    const auto first = left.lexically_normal().native();
    const auto second = right.lexically_normal().native();
    return CompareStringOrdinal(first.c_str(), -1, second.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool PictureOnDisk(const std::filesystem::path& file) {
    const auto extension = file.extension().wstring();
    bool image = false;
    for (const wchar_t* kind : {L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".webp"})
        if (CompareStringOrdinal(extension.c_str(), -1, kind, -1, TRUE) == CSTR_EQUAL) image = true;
    if (!image) return false;
    std::error_code error;
    return std::filesystem::is_regular_file(file, error) && !error;
}

// SHFileOperation pumps messages. Calling it with the editor as owner, from that
// editor's own WM_COMMAND, reenters the dialog and takes the process down. The
// caller runs this only after the editor has closed, and with no owner window.
bool RecyclePicture(const std::filesystem::path& file) {
    if (!file.is_absolute() || !PictureOnDisk(file)) return false;
    auto path = file.wstring();
    path.push_back(L'\0');
    SHFILEOPSTRUCTW operation{};
    operation.wFunc = FO_DELETE;
    operation.pFrom = path.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    if (SHFileOperationW(&operation) != 0 || operation.fAnyOperationsAborted) return false;
    std::error_code error;
    return !std::filesystem::exists(file, error);
}

void DropPicturesStillUsed(EditorState& state, std::wstring_view remaining) {
    if (state.retiring.empty()) return;
    std::vector<std::filesystem::path> kept;
    for (const auto& link : todo::ImageLinks(remaining))
        kept.push_back(ResolveImage(state, link.link));
    state.retiring.erase(std::remove_if(state.retiring.begin(), state.retiring.end(),
        [&](const std::filesystem::path& file) {
            return std::any_of(kept.begin(), kept.end(), [&](const std::filesystem::path& item) {
                return SamePicture(item, file);
            });
        }), state.retiring.end());
}

void RecycleRetiredPictures(View& view, const std::vector<std::filesystem::path>& files) {
    if (files.empty()) return;
    bool failed = false;
    for (const auto& file : files)
        if (!RecyclePicture(file)) failed = true;
    if (failed) Report(view, L"正文已写回，但图片文件没能移到回收站。");
}

void UsePreview(HWND dialog, EditorState& state, int index, int action) {
    if (index < 0 || static_cast<std::size_t>(index) >= state.previews.size()) return;
    if (action == previewDelete) {
        if (state.checkbox) return;
        const auto file = state.previews[static_cast<std::size_t>(index)].file;
        const bool present = PictureOnDisk(file);
        const std::wstring prompt = present
            ? L"从正文去掉这张图片？\n点写回后，会把 " + file.filename().wstring() + L" 移到回收站。"
            : std::wstring(L"从正文去掉这个图片链接？文件已经找不到。");
        if (MessageBoxW(dialog, prompt.c_str(), L"删除图片",
                MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
        const HWND body = GetDlgItem(dialog, 4115);
        const auto next = todo::WithoutImageLink(BodyText(body), static_cast<std::size_t>(index));
        state.previewGuard = true;
        SendMessageW(body, EM_SETSEL, 0, -1);
        SendMessageW(body, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(next.c_str()));
        state.previewGuard = false;
        if (present && std::none_of(state.retiring.begin(), state.retiring.end(),
                [&](const std::filesystem::path& item) { return SamePicture(item, file); }))
            state.retiring.push_back(file);
        RefreshImagePreviews(dialog, state);
        SetFocus(body);
        SetDlgItemTextW(dialog, 4113, present
            ? L"已从正文去掉。点写回后，图片文件会进回收站；取消则文件不动。"
            : L"图片文件已经不在，已从正文去掉链接。点写回后生效。");
        return;
    }
    if (action != previewOpen) return;
    const auto file = state.previews[static_cast<std::size_t>(index)].file;
    std::error_code error;
    if (file.empty() || !std::filesystem::is_regular_file(file, error) || error) {
        SetDlgItemTextW(dialog, 4113, L"找不到这张图片。点右侧 × 可以去掉正文里的链接。");
        return;
    }
    const auto opened = reinterpret_cast<INT_PTR>(ShellExecuteW(dialog, L"open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    SetDlgItemTextW(dialog, 4113, opened > 32 ? L"已打开图片。" : L"系统没有打开这张图片。");
}

INT_PTR CALLBACK VisualProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* state = reinterpret_cast<EditorState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        constexpr const wchar_t* statuses[]{L"TODO", L"NEXT", L"DONE", L"CNCL"};
        constexpr const wchar_t* priorities[]{L"无优先级", L"A", L"B", L"C"};
        if (state->creating) {
            FillChoice(dialog, 4105, statuses, 4, L"TODO");
            FillChoice(dialog, 4107, priorities, 4, L"无优先级");
            const auto place = todo::ActivePlace(state->view->settings);
            const auto file = !state->createFile.empty() ? state->createFile
                : state->view->org ? PlacePath(state->view->settings.orgFolder, place.file)
                                   : std::filesystem::path();
            const auto parent = state->createParent.empty() ? place.parent : state->createParent;
            std::wstring fileLabel = L"本机待办";
            if (state->view->org) {
                std::error_code error;
                const auto relative = std::filesystem::relative(file, state->view->settings.orgFolder, error);
                fileLabel = !error && !relative.empty() ? relative.wstring() : file.filename().wstring();
            }
            SetDlgItemTextW(dialog, 4101, fileLabel.c_str());
            if (state->view->org) {
                ShowWindow(GetDlgItem(dialog, 4101), SW_HIDE);
                const HWND files = GetDlgItem(dialog, 4125);
                FillFileChoices(files, state->view->settings.orgFolder, file);
                const HWND parents = GetDlgItem(dialog, 4123);
                FillParentChoices(parents, state->view->settings.orgFolder,
                    ChosenPlaceFile(dialog, 4125, state->view->settings.orgFolder));
                SelectParent(parents, parent);
            } else {
                ShowWindow(GetDlgItem(dialog, 4122), SW_HIDE);
                ShowWindow(GetDlgItem(dialog, 4123), SW_HIDE);
                ShowWindow(GetDlgItem(dialog, 4125), SW_HIDE);
            }
            SetDlgItemTextW(dialog, IDOK, L"新建");
            EnableWindow(GetDlgItem(dialog, 4116), FALSE);
            SetDlgItemTextW(dialog, 4113, state->view->org
                ? L"新建写入上面的文件。选父标题后放到该标题的子项末尾。"
                : L"新建一条本机待办。");
        } else {
        const auto& item = state->view->items[state->index];
        state->checkbox = item.checkbox;
        SetDlgItemTextW(dialog, 4102, item.text.c_str());
        if (item.plain) {
            constexpr const wchar_t* plainStatuses[]{L"普通", L"TODO", L"NEXT", L"DONE", L"CNCL"};
            FillChoice(dialog, 4105, plainStatuses, 5, L"普通");
        } else {
            FillChoice(dialog, 4105, statuses, 4, item.status.empty() ? L"TODO" : item.status);
        }
        FillChoice(dialog, 4107, priorities, 4, item.priority ? std::wstring(1, item.priority) : L"无优先级");
        SetDlgItemTextW(dialog, 4108, JoinTags(item.tags).c_str());
        SetDlgItemTextW(dialog, 4110, item.scheduled.c_str());
        SetDlgItemTextW(dialog, 4112, item.deadline.c_str());
        const auto source = item.file.empty() ? L"本机待办" : item.file.c_str();
        SetDlgItemTextW(dialog, 4101, source);
        if (!state->checkbox && state->view->org) {
            const auto entry = orgtasks::ReadEntry(state->view->settings.orgFolder, item.anchor);
            state->originalBody = entry ? *entry : L"";
        } else if (!state->checkbox) {
            state->originalBody = item.body;
        }
        SetDlgItemTextW(dialog, 4115, state->originalBody.c_str());
        const bool readOnly = state->checkbox;
        EnableWindow(GetDlgItem(dialog, 4115), !readOnly);
        EnableWindow(GetDlgItem(dialog, 4116), !readOnly);
        SetDlgItemTextW(dialog, 4113, state->checkbox ? L"复选框条目；保存会更新勾选状态。" :
            L"正文与备注含标题行，是这条的全部文本。写回时上面的字段更新头几行，其余原文保留。");
            ShowWindow(GetDlgItem(dialog, 4122), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 4123), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 4125), SW_HIDE);
        }
        for (const int id : {4102, 4105, 4107, 4108, 4110, 4112, 4115, 4123, 4125}) {
            if (state->view->host.font) SendDlgItemMessageW(dialog, id, WM_SETFONT,
                reinterpret_cast<WPARAM>(state->view->host.font), FALSE);
        }
        RefreshImagePreviews(dialog, *state);
        return TRUE;
    }
    auto* state = reinterpret_cast<EditorState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_DESTROY && state) {
        ReleasePreviews(*state);
        return FALSE;
    }
    if (message == WM_SHOWWINDOW && state && wParam && !state->bodySlotKnown) {
        RefreshImagePreviews(dialog, *state);
        return FALSE;
    }
    if (!state || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (LOWORD(wParam) >= previewBase && LOWORD(wParam) < previewBase + previewLimit) {
        UsePreview(dialog, *state, LOWORD(wParam) - previewBase, HIWORD(wParam));
        return TRUE;
    }
    if (LOWORD(wParam) == 4115 && (HIWORD(wParam) == EN_CHANGE || HIWORD(wParam) == EN_UPDATE) && !state->previewGuard) {
        RefreshImagePreviews(dialog, *state);
        return TRUE;
    }
    if (LOWORD(wParam) == 4116) {
        ChooseAndInsertImages(dialog, *state);
        return TRUE;
    }
    if (LOWORD(wParam) == 4121) {
        OpenExternal(dialog, *state);
        return TRUE;
    }
    if (LOWORD(wParam) == 4124) {
        OpenCommand(dialog, *state);
        return TRUE;
    }
    if (LOWORD(wParam) == 4125 && HIWORD(wParam) == CBN_SELCHANGE && state->creating && state->view->org) {
        const auto file = ChosenPlaceFile(dialog, 4125, state->view->settings.orgFolder);
        FillParentChoices(GetDlgItem(dialog, 4123), state->view->settings.orgFolder, file);
        SetDlgItemTextW(dialog, 4113, L"新建写入上面的文件。选父标题后放到该标题的子项末尾。");
        return TRUE;
    }
    if (LOWORD(wParam) != IDOK) return FALSE;
    const auto title = FieldText(dialog, 4102);
    if (title.empty()) {
        SetDlgItemTextW(dialog, 4113, L"标题不能为空。");
        return TRUE;
    }
    auto edit = state->creating ? orgtasks::Edit{} : EditFrom(state->view->items[state->index]);
    edit.title = title;
    edit.status = Choice(dialog, 4105);
    edit.plain = edit.status == L"普通";
    if (edit.plain) edit.status.clear();
    else if (edit.status.empty()) edit.status = L"TODO";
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
        edit.body = orgtasks::TextBelowHeadline(text);
        // Resolve while the entry still has its file path. Reload replaces the list.
        DropPicturesStillUsed(*state, text);
    }
    if (state->creating) {
        const auto file = state->view->org ? ChosenPlaceFile(dialog, 4125, state->view->settings.orgFolder)
                                           : std::filesystem::path();
        const auto parentKey = ChosenParentKey(dialog, 4123);
        const auto parent = state->view->org ? ParentAnchor(state->view->settings.orgFolder, file, parentKey) : 0;
        if (state->view->org && !parentKey.empty() && !parent) {
            SetDlgItemTextW(dialog, 4113, L"这个父标题已经不在文件里，请重新选择。");
            return TRUE;
        }
        if (CreateItem(*state->view, edit, file, parent, parentKey)) EndDialog(dialog, IDOK);
        else SetDlgItemTextW(dialog, 4113, L"新建失败，原文未改动。");
        return TRUE;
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
const todo::Item* SelectedItem(const View& view) {
    if (view.selected < 0 || view.selected >= static_cast<int>(view.visible.size())) return nullptr;
    const auto index = view.visible[static_cast<std::size_t>(view.selected)];
    if (index >= view.items.size()) return nullptr;
    return &view.items[index];
}

void PlaceUnderSelection(const View& view, EditorState& state) {
    const auto* item = SelectedItem(view);
    if (!item || item->path.empty() || item->checkbox || !item->anchor) return;
    state.createFile = item->path;
    state.createParent = todo::PlaceParentKey(item->level, item->text);
}

void ShowVisualEditor(View& view, int visual) {
    const bool creating = visual < 0;
    if (!creating && visual >= static_cast<int>(view.visible.size())) return;
    view.revealed = -1;
    EditorState state{};
    state.view = &view;
    state.creating = creating;
    if (creating) PlaceUnderSelection(view, state);
    else state.index = view.visible[static_cast<std::size_t>(visual)];
    const Field fields[]{
        {FieldKind::Label, 4100, L"修改常用 Org 字段；原有属性抽屉会保留。", 8, 6, 250, 10},
        {FieldKind::Label, 4101, L"", 8, 20, 250, 10},
        {FieldKind::Choice, 4125, L"", 8, 18, 250, 80},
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
        {FieldKind::Label, 4117, L"全部文本", 8, 108, 120, 12},
        {FieldKind::Button, 4116, L"插入图片", 196, 106, 70, 14},
        {FieldKind::Multiline, 4115, L"", 8, 124, 258, 96},
        {FieldKind::Label, 4122, L"父标题", 8, 226, 40, 12},
        {FieldKind::Choice, 4123, L"", 52, 224, 214, 90},
        {FieldKind::Label, 4113, L"", 8, 244, 258, 12},
        {FieldKind::Button, 4121, L"外部打开", 8, 260, 58, 16},
        {FieldKind::Button, 4124, L"命令打开", 70, 260, 58, 16},
        {FieldKind::Okay, IDOK, creating ? L"新建" : L"写回", 164, 260, 52, 16},
        {FieldKind::Cancel, IDCANCEL, L"取消", 220, 260, 46, 16},
    };
    const auto closed = ShowDialog(view, creating ? L"新建待办" : L"可视化编辑条目", 274, 284, fields, std::size(fields),
        VisualProc, reinterpret_cast<LPARAM>(&state));
    // The png stays on disk until the write has succeeded and this dialog is gone.
    if (closed == IDOK) RecycleRetiredPictures(view, state.retiring);
}

struct MoveState {
    View* view = nullptr;
    std::size_t index = 0;
    std::vector<std::filesystem::path> files;
    std::vector<std::uint64_t> anchors;
    orgtasks::MoveTarget target;
    std::wstring parentKey;
};

void FillMoveParents(HWND dialog, MoveState& state) {
    const auto selected = SendDlgItemMessageW(dialog, 4102, CB_GETCURSEL, 0, 0);
    if (selected < 0 || static_cast<std::size_t>(selected) >= state.files.size()) return;
    const auto& item = state.view->items[state.index];
    const auto& file = state.files[static_cast<std::size_t>(selected)];
    FillParentChoices(GetDlgItem(dialog, 4104), state.view->settings.orgFolder, file,
        SameFile(file, item.path) ? item.anchor : 0);
}

INT_PTR CALLBACK MoveProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* state = reinterpret_cast<MoveState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        const HWND list = GetDlgItem(dialog, 4102);
        const auto place = todo::ActivePlace(state->view->settings);
        const auto preferred = PlacePath(state->view->settings.orgFolder, place.file);
        int selected = 0;
        bool found = false;
        for (int index = 0; index < static_cast<int>(state->files.size()); ++index) {
            const auto& file = state->files[static_cast<std::size_t>(index)];
            std::error_code relativeError;
            const auto relative = std::filesystem::relative(file, state->view->settings.orgFolder, relativeError);
            const auto label = !relativeError && !relative.empty() && !relative.is_absolute()
                ? relative.wstring() : file.filename().wstring();
            SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            if (!found && SameFile(file, preferred)) {
                selected = index;
                found = true;
            }
        }
        if (!found) {
            const auto& current = state->view->items[state->index].path;
            for (int index = 0; index < static_cast<int>(state->files.size()); ++index)
                if (SameFile(state->files[static_cast<std::size_t>(index)], current)) selected = index;
        }
        if (!state->files.empty()) SendMessageW(list, CB_SETCURSEL, selected, 0);
        FillMoveParents(dialog, *state);
        if (found) SelectParent(GetDlgItem(dialog, 4104), place.parent);
        return TRUE;
    }
    auto* state = reinterpret_cast<MoveState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!state || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == 4102 && HIWORD(wParam) == CBN_SELCHANGE) {
        FillMoveParents(dialog, *state);
        return TRUE;
    }
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (LOWORD(wParam) != IDOK) return FALSE;
    const auto selected = SendDlgItemMessageW(dialog, 4102, CB_GETCURSEL, 0, 0);
    if (selected < 0 || static_cast<std::size_t>(selected) >= state->files.size()) return TRUE;
    state->target.file = state->files[static_cast<std::size_t>(selected)];
    state->target.after = ChosenParent(dialog, 4104);
    state->target.asChild = state->target.after != 0;
    state->parentKey = ChosenParentKey(dialog, 4104);
    EndDialog(dialog, IDOK);
    return TRUE;
}

void MoveItems(View& view, const std::vector<std::size_t>& indexes) {
    if (!view.org || indexes.empty() || indexes.front() >= view.items.size()) return;
    MoveState state{&view, indexes.front(), {}, {}, {}, {}};
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator entry(view.settings.orgFolder,
             std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && entry != end; entry.increment(error)) {
        if (!entry->is_regular_file(error) || error) continue;
        auto extension = entry->path().extension().wstring();
        for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
        if (extension == L".org") state.files.push_back(entry->path());
    }
    if (state.files.empty()) {
        Report(view, L"没有可移动到的 Org 文件。");
        return;
    }
    const Field fields[]{
        {FieldKind::Label, 4100, L"目标文件", 8, 8, 204, 12},
        {FieldKind::Choice, 4102, L"", 8, 22, 204, 80},
        {FieldKind::Label, 4103, L"目标父级", 8, 48, 204, 12},
        {FieldKind::Choice, 4104, L"", 8, 62, 204, 120},
        {FieldKind::Label, 4105, L"放到所选父级的子项末尾；顶层则追加到文件末尾。", 8, 90, 204, 20},
        {FieldKind::Okay, IDOK, L"移动", 112, 114, 48, 16},
        {FieldKind::Cancel, IDCANCEL, L"取消", 164, 114, 48, 16},
    };
    if (ShowDialog(view, L"移动 Org 条目", 220, 138, fields, std::size(fields),
            MoveProc, reinterpret_cast<LPARAM>(&state)) != IDOK) return;
    std::vector<std::uint64_t> home;
    std::vector<std::uint64_t> away;
    for (const auto index : indexes) {
        if (index >= view.items.size()) continue;
        const auto& item = view.items[index];
        (SameFile(item.path, state.target.file) ? home : away).push_back(item.anchor);
    }
    const auto byLine = [](std::uint64_t left, std::uint64_t right) { return left > right; };
    std::sort(home.begin(), home.end(), byLine);
    std::sort(away.begin(), away.end(), byLine);
    // Items already in the destination move first. Later files keep their anchors
    // because an insert there does not change any other file's line numbers.
    int moved = 0;
    int failed = 0;
    for (const auto anchor : home) {
        if (orgtasks::Move(view.settings.orgFolder, anchor, state.target) == orgtasks::Result::Ok) ++moved;
        else ++failed;
    }
    for (const auto anchor : away) {
        if (orgtasks::Move(view.settings.orgFolder, anchor, state.target) == orgtasks::Result::Ok) ++moved;
        else ++failed;
    }
    if (moved) RememberPlace(view, state.target.file, state.parentKey);
    if (moved) Reload(view);
    Report(view, failed ? (moved ? L"有条目没能移动，原文已保留。" : L"移动失败，原文已保留。") : L"");
}

void MoveItem(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    MoveItems(view, {view.visible[static_cast<std::size_t>(visual)]});
}

void DropAsChild(View& view, int fromVisual, int ontoVisual) {
    if (!view.org || fromVisual == ontoVisual) return;
    if (fromVisual < 0 || ontoVisual < 0 || fromVisual >= static_cast<int>(view.visible.size()) ||
        ontoVisual >= static_cast<int>(view.visible.size())) return;
    const auto from = view.visible[static_cast<std::size_t>(fromVisual)];
    const auto onto = view.visible[static_cast<std::size_t>(ontoVisual)];
    if (from >= view.items.size() || onto >= view.items.size()) return;
    const auto& child = view.items[from];
    const auto& parent = view.items[onto];
    if (parent.checkbox || !parent.anchor || parent.path.empty() || !child.anchor) {
        Report(view, L"只能拖到标题上，成为它的子标题。");
        return;
    }
    orgtasks::MoveTarget target;
    target.file = parent.path;
    target.after = parent.anchor;
    target.asChild = true;
    const auto result = orgtasks::Move(view.settings.orgFolder, child.anchor, target);
    if (result == orgtasks::Result::Ok) {
        view.opened.insert(todo::TreeKey(parent));
        Reload(view);
        Report(view, L"");
        return;
    }
    Report(view, result == orgtasks::Result::Rejected ? L"不能拖到自己或它的子标题下。" : L"移动失败，原文已保留。");
}

struct ConfirmState { const wchar_t* prompt = nullptr; };
INT_PTR CALLBACK ConfirmProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        const auto* state = reinterpret_cast<const ConfirmState*>(lParam);
        if (state && state->prompt) SetDlgItemTextW(dialog, 4300, state->prompt);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, LOWORD(wParam));
        return TRUE;
    }
    return FALSE;
}

bool ConfirmRemove(View& view, const wchar_t* prompt) {
    // A fence-owned message box disables Progman for the whole desktop. This dialog
    // goes through DialogOwner, so the desktop stays usable if the user cancels.
    ConfirmState confirm{prompt};
    const Field fields[]{
        {FieldKind::Label, 4300, L"", 8, 8, 248, 24},
        {FieldKind::Button, IDOK, L"删除", 148, 40, 48, 16},
        {FieldKind::Okay, IDCANCEL, L"取消", 202, 40, 48, 16},
    };
    return ShowDialog(view, L"删除待办", 260, 66, fields, std::size(fields),
        ConfirmProc, reinterpret_cast<LPARAM>(&confirm)) == IDOK;
}

void RemoveItems(View& view, std::vector<std::size_t> indexes) {
    std::sort(indexes.begin(), indexes.end());
    indexes.erase(std::unique(indexes.begin(), indexes.end()), indexes.end());
    indexes.erase(std::remove_if(indexes.begin(), indexes.end(), [&](std::size_t index) {
        return index >= view.items.size();
    }), indexes.end());
    if (indexes.empty()) {
        Report(view, L"请先点击选择一条待办。");
        return;
    }
    if (!view.org) {
        if (indexes.size() > 1) {
            const auto prompt = L"删除这 " + std::to_wstring(indexes.size()) + L" 条待办？";
            if (!ConfirmRemove(view, prompt.c_str())) return;
        }
        std::sort(indexes.begin(), indexes.end(), [](std::size_t left, std::size_t right) { return left > right; });
        for (const auto index : indexes)
            view.items.erase(view.items.begin() + static_cast<std::ptrdiff_t>(index));
        view.picked.clear();
        view.selected = -1;
        view.revealed = -1;
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return;
    }
    const auto prompt = indexes.size() == 1
        ? std::wstring(L"删除这条待办？Org 条目会移入回收站。")
        : L"删除这 " + std::to_wstring(indexes.size()) + L" 条待办？将移入回收站。";
    if (!ConfirmRemove(view, prompt.c_str())) return;
    std::vector<std::uint64_t> anchors;
    anchors.reserve(indexes.size());
    for (const auto index : indexes) anchors.push_back(view.items[index].anchor);
    // Higher lines first. Removing a later headline does not move the earlier anchors.
    std::sort(anchors.begin(), anchors.end(), [](std::uint64_t left, std::uint64_t right) { return left > right; });
    int removed = 0;
    int failed = 0;
    for (const auto anchor : anchors) {
        if (orgtasks::Remove(view.settings.orgFolder, anchor) == orgtasks::Result::Ok) ++removed;
        else ++failed;
    }
    if (removed) Reload(view);
    else {
        view.picked.clear();
        view.selected = -1;
        view.revealed = -1;
        InvalidateRect(view.window, nullptr, FALSE);
    }
    Report(view, failed ? (removed ? L"有条目没能删除，原文已保留。" : L"删除失败，原文已保留。") : L"");
}

void RemoveItem(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    RemoveItems(view, {view.visible[static_cast<std::size_t>(visual)]});
}

struct DateState {
    View* view = nullptr;
    std::size_t index = 0;
    std::wstring scheduled;
    std::wstring deadline;
};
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
    const auto scheduled = FieldText(dialog, 4201);
    const auto deadline = FieldText(dialog, 4202);
    if (!ValidDate(scheduled) || !ValidDate(deadline)) {
        SetDlgItemTextW(dialog, 4203, L"日期格式为 YYYY-MM-DD，必须是有效日期。");
        return TRUE;
    }
    state->scheduled = scheduled;
    state->deadline = deadline;
    EndDialog(dialog, IDOK);
    return TRUE;
}

void ShiftDates(View& view, const std::vector<std::size_t>& indexes) {
    if (!view.org || indexes.empty() || indexes.front() >= view.items.size()) return;
    DateState state{&view, indexes.front(), {}, {}};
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
    if (ShowDialog(view, L"设置计划与截止日期", 220, 108, fields, std::size(fields),
            DateProc, reinterpret_cast<LPARAM>(&state)) != IDOK) return;
    struct Job { std::uint64_t anchor; orgtasks::Edit edit; };
    std::vector<Job> jobs;
    for (const auto index : indexes) {
        if (index >= view.items.size()) continue;
        auto edit = EditFrom(view.items[index]);
        edit.scheduled = state.scheduled;
        edit.deadline = state.deadline;
        jobs.push_back({view.items[index].anchor, std::move(edit)});
    }
    // Bottom headlines first, so a longer planning block cannot move anchors still waiting.
    std::sort(jobs.begin(), jobs.end(), [](const Job& left, const Job& right) { return left.anchor > right.anchor; });
    int failed = 0;
    for (const auto& job : jobs)
        if (orgtasks::Update(view.settings.orgFolder, job.anchor, job.edit) != orgtasks::Result::Ok) ++failed;
    Reload(view);
    Report(view, failed ? L"有日期没能写回，原文已保留。" : L"");
}

void ShiftDate(View& view, int visual) {
    if (visual < 0 || visual >= static_cast<int>(view.visible.size())) return;
    ShiftDates(view, {view.visible[static_cast<std::size_t>(visual)]});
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
    if (item.plain) return;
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
    const auto draft = WindowText(view.compose);
    const auto body = text::Trim(std::wstring_view(draft));
    if (body.empty()) return;
    if (!view.org) {
        todo::Item item;
        item.text = std::wstring(body);
        view.items.insert(view.items.begin(), std::move(item));
        SetWindowTextW(view.compose, L"");
        SaveLocal(view);
        InvalidateRect(view.window, nullptr, FALSE);
        return;
    }
    const auto place = todo::ActivePlace(view.settings);
    const auto file = PlacePath(view.settings.orgFolder, place.file);
    orgtasks::Edit edit;
    edit.title = std::wstring(body);
    edit.status = L"TODO";
    const auto parent = ParentAnchor(view.settings.orgFolder, file, place.parent);
    const auto result = orgtasks::AddEntry(view.settings.orgFolder, file, edit, parent);
    Report(view, result == orgtasks::Result::Ok ? L"" : L"Org \u65b0\u589e\u5931\u8d25");
    if (result == orgtasks::Result::Ok) {
        SetWindowTextW(view.compose, L"");
        RememberPlace(view, file, parent ? place.parent : std::wstring{});
        Reload(view);
    }
}

constexpr wchar_t titleClass[] = L"DeskFences.TodoTitlePopup";
constexpr UINT titleClose = WM_APP + 1;

void CopyWindowText(HWND from, HWND to) {
    SetWindowTextW(to, WindowText(from).c_str());
}

void FocusPopup(HWND window) {
    const HWND foreground = GetForegroundWindow();
    const DWORD foregroundThread = GetWindowThreadProcessId(foreground, nullptr);
    const DWORD current = GetCurrentThreadId();
    const bool attached = foregroundThread && foregroundThread != current &&
        AttachThreadInput(foregroundThread, current, TRUE);
    SetForegroundWindow(window);
    SetFocus(window);
    if (attached) AttachThreadInput(foregroundThread, current, FALSE);
}

void CloseTitleEdit(View& view, bool commit) {
    if (!view.titleHost) return;
    const HWND target = view.titleTarget;
    const bool adds = view.titleAdds;
    if (commit && view.titleEdit && target) CopyWindowText(view.titleEdit, target);
    else if (!commit && target) SetWindowTextW(target, view.titleUndo.c_str());
    const HWND host = std::exchange(view.titleHost, nullptr);
    view.titleEdit = nullptr;
    view.titleTarget = nullptr;
    view.titleAdds = false;
    view.titleUndo.clear();
    if (host) DestroyWindow(host);
    if (commit && adds) Add(view);
    else if (commit && view.org && target && GetDlgCtrlID(target) == searchId) {
        view.revealed = -1;
        InvalidateRect(view.window, nullptr, FALSE);
    }
}

LRESULT CALLBACK TitleFieldProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                 UINT_PTR, DWORD_PTR data) {
    auto* view = reinterpret_cast<View*>(data);
    if (view && ((message == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_ESCAPE)) ||
        (message == WM_CHAR && (wParam == L'\r' || wParam == L'\n')))) {
        if (message == WM_KEYDOWN) CloseTitleEdit(*view, wParam == VK_RETURN);
        return 0;
    }
    if (view && message == WM_KILLFOCUS && view->titleHost &&
        reinterpret_cast<HWND>(wParam) != view->titleHost)
        PostMessageW(view->titleHost, titleClose, 1, 0);
    return DefSubclassProc(window, message, wParam, lParam);
}

void CenterFieldText(HWND field);

LRESULT CALLBACK TitleProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* view = reinterpret_cast<View*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
    case WM_NCCREATE: {
        auto* created = reinterpret_cast<View*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        created->titleHost = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
        return TRUE;
    }
    case WM_CREATE: {
        if (!view || !view->titleTarget) return -1;
        RECT client{};
        GetClientRect(window, &client);
        const bool compose = view->titleAdds;
        const int pad = Scale(*view, 4);
        view->titleEdit = CreateWindowExW(0, L"EDIT", nullptr,
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT | ES_MULTILINE,
            pad, 0, std::max(0, static_cast<int>(client.right) - pad - Scale(*view, 4)), client.bottom,
            window, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!view->titleEdit) return -1;
        SetWindowSubclass(view->titleEdit, TitleFieldProc, 5, reinterpret_cast<DWORD_PTR>(view));
        if (view->host.font)
            SendMessageW(view->titleEdit, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
        CenterFieldText(view->titleEdit);
        CopyWindowText(view->titleTarget, view->titleEdit);
        SendMessageW(view->titleEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(
            compose ? L"输入标题，按 Enter 新建" : searchCue));
        SendMessageW(view->titleEdit, EM_SETSEL, 0, -1);
        return 0;
    }
    case WM_SIZE:
        if (view && view->titleEdit) {
            const int pad = Scale(*view, 4);
            MoveWindow(view->titleEdit, pad, 0,
                std::max(0, static_cast<int>(LOWORD(lParam)) - pad * 2), HIWORD(lParam), TRUE);
            CenterFieldText(view->titleEdit);
        }
        return 0;
    case WM_CTLCOLOREDIT:
        if (!view) return 0;
        PaintField(*view, reinterpret_cast<HWND>(lParam), reinterpret_cast<HDC>(wParam), view->titleAdds);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    case WM_ERASEBKGND:
        if (view) {
            RECT rect{};
            GetClientRect(window, &rect);
            const COLORREF fill = view->titleAdds ? RGB(
                std::min(255, GetRValue(view->host.body) + 10),
                std::min(255, GetGValue(view->host.body) + 12),
                std::min(255, GetBValue(view->host.body) + 16)) : view->host.body;
            SetDCBrushColor(reinterpret_cast<HDC>(wParam), fill);
            FillRect(reinterpret_cast<HDC>(wParam), &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            return 1;
        }
        return 0;
    case titleClose:
        if (view) CloseTitleEdit(*view, wParam != 0);
        return 0;
    case WM_CLOSE:
        if (view) CloseTitleEdit(*view, false);
        return 0;
    case WM_NCDESTROY:
        if (view && view->titleHost == window) {
            view->titleHost = nullptr;
            view->titleEdit = nullptr;
            view->titleTarget = nullptr;
            view->titleAdds = false;
            view->titleUndo.clear();
        }
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

int TextHeight(const View& view) {
    const HFONT font = view.host.font ? view.host.font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    const HDC dc = GetDC(view.window);
    const auto previous = SelectObject(dc, font);
    TEXTMETRICW metric{};
    GetTextMetricsW(dc, &metric);
    SelectObject(dc, previous);
    ReleaseDC(view.window, dc);
    return std::max(1, static_cast<int>(metric.tmHeight));
}

void CenterFieldText(HWND field) {
    if (!field) return;
    RECT client{};
    GetClientRect(field, &client);
    const HDC dc = GetDC(field);
    const auto font = reinterpret_cast<HFONT>(SendMessageW(field, WM_GETFONT, 0, 0));
    const auto previous = SelectObject(dc, font ? font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT)));
    TEXTMETRICW metric{};
    GetTextMetricsW(dc, &metric);
    SelectObject(dc, previous);
    ReleaseDC(field, dc);
    const int text = std::max(1, static_cast<int>(metric.tmHeight));
    const int spare = std::max(0, static_cast<int>(client.bottom) - text);
    RECT format{0, spare / 2, client.right, client.bottom - spare / 2};
    SendMessageW(field, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&format));
}

void FollowTitlePopup(View& view) {
    if (!view.titleHost || !view.titleTarget) return;
    if (!IsWindow(view.titleHost) || !IsWindow(view.titleTarget)) return;
    RECT next{};
    RECT current{};
    if (!GetWindowRect(view.titleTarget, &next) || !GetWindowRect(view.titleHost, &current)) return;
    if (EqualRect(&current, &next)) return;
    SetWindowPos(view.titleHost, nullptr, next.left, next.top,
        std::max(1, static_cast<int>(next.right - next.left)),
        std::max(1, static_cast<int>(next.bottom - next.top)),
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

constexpr UINT_PTR fenceFollowId = 7;

LRESULT CALLBACK FenceFollowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR, DWORD_PTR data) {
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window, FenceFollowProc, fenceFollowId);
    const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (message == WM_WINDOWPOSCHANGED)
        if (auto* view = reinterpret_cast<View*>(data)) FollowTitlePopup(*view);
    return result;
}

bool ValidFilterName(std::wstring_view name) {
    return !name.empty() && name.size() <= 32 && name.find_first_of(L"\t\r\n") == name.npos;
}

struct FilterNameState { std::wstring name; };

INT_PTR CALLBACK FilterNameProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        SendDlgItemMessageW(dialog, 4401, EM_SETLIMITTEXT, 32, 0);
        return TRUE;
    }
    auto* state = reinterpret_cast<FilterNameState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!state || message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (LOWORD(wParam) != IDOK) return FALSE;
    const auto name = FieldText(dialog, 4401);
    if (!ValidFilterName(name)) {
        SetDlgItemTextW(dialog, 4402, L"请填一个不超过 32 字的名称。");
        return TRUE;
    }
    state->name = name;
    EndDialog(dialog, IDOK);
    return TRUE;
}

void SaveCurrentFilter(View& view) {
    const auto typed = WindowText(view.search);
    const auto query = std::wstring(text::Trim(typed));
    if (query.empty()) {
        Report(view, L"请先在筛选框里输入内容。");
        return;
    }
    if (query.size() > 240) {
        Report(view, L"筛选太长。");
        return;
    }
    FilterNameState state;
    const Field fields[]{
        {FieldKind::Label, 4400, L"给当前筛选起个名字。同名会覆盖。", 8, 8, 204, 12},
        {FieldKind::Edit, 4401, L"", 8, 24, 204, 14},
        {FieldKind::Label, 4402, L"", 8, 42, 204, 12},
        {FieldKind::Okay, IDOK, L"保存", 108, 60, 48, 16},
        {FieldKind::Cancel, IDCANCEL, L"取消", 162, 60, 48, 16},
    };
    if (ShowDialog(view, L"保存筛选", 220, 84, fields, std::size(fields),
            FilterNameProc, reinterpret_cast<LPARAM>(&state)) != IDOK) return;
    bool replaced = false;
    for (auto& filter : view.savedFilters) {
        if (filter.first != state.name) continue;
        filter.second = std::wstring(query);
        replaced = true;
        break;
    }
    if (!replaced) {
        if (static_cast<int>(view.savedFilters.size()) >= maxSavedFilters) {
            Report(view, L"最多保存 24 个筛选。");
            return;
        }
        view.savedFilters.emplace_back(state.name, std::wstring(query));
    }
    Report(view, WriteFilters(view) ? L"" : L"筛选没有保存。");
}

// The search box and the fixed filter in the settings take the same grammar.
void ShowSearchHelp(View& view) {
    struct Line { const wchar_t* term; const wchar_t* meaning; };
    constexpr Line lines[]{
        {L"词", L"标题里有这个词；几个词用空格分开，都要有"},
        {L"\"短语\"", L"连在一起完整匹配"},
        {L"a|b  或  a OR b", L"满足其中一个就行"},
        {L"-词", L"排除标题里有这个词的"},
        {L"status:TODO", L"状态：TODO NEXT DONE CNCL"},
        {L"priority:A", L"优先级，只写一个字母：A、B、C…"},
        {L"tag:工作", L"带这个标签"},
        {L"file:inbox.org", L"所在文件，可以用逗号写多个；file:all 是全部"},
        {L"level:2", L"几级标题；也可写 >=2、<=1、>1、<3、2..3"},
        {L"parent:父标题", L"上一级标题里有这个词；parent:none 是顶层"},
        {L"under:父标题", L"上面任何一级标题里有这个词"},
        {L"- [ ] 清单项", L"算它所在标题的下一级，上一级标题就是它的父标题"},
        {L"deadline:today", L"截止日期；scheduled: 计划日期，closed: 完成日期"},
        {L"日期写法", L"today、yesterday、2026-12-31；范围用 a..b"},
        {L"日期比较", L"deadline:>=today、closed:<2026-01-01"},
        {L"组合", L"空格表示并且，例如 level:3 status:TODO parent:工作"},
        {L"", L""},
        {L"", L"“待办设置”里的固定筛选用同样的写法。"},
    };
    std::vector<Field> fields;
    int y = 8;
    for (const auto& line : lines) {
        const auto row = static_cast<short>(y);
        fields.push_back({FieldKind::Label, 4500, line.term, 8, row, 62, 10});
        fields.push_back({FieldKind::Label, 4500, line.meaning, 74, row, 248, 10});
        y += 14;
    }
    fields.push_back({FieldKind::Okay, IDOK, L"关闭", 274, static_cast<short>(y + 4), 48, 16});
    // ConfirmProc only closes on OK and Cancel when it has no prompt to fill in.
    ShowDialog(view, L"搜索语法", 330, static_cast<short>(y + 28), fields.data(), fields.size(), ConfirmProc, 0);
}

void ShowFilterMenu(View& view) {
    HWND button = nullptr;
    for (const auto candidate : view.actions)
        if (candidate && GetDlgCtrlID(candidate) == filterId) button = candidate;
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;
    if (view.savedFilters.empty()) AppendMenuW(menu, MF_GRAYED | MF_STRING, 1, L"（没有保存的筛选）");
    else {
        for (std::size_t index = 0; index < view.savedFilters.size(); ++index)
            AppendMenuW(menu, MF_STRING, static_cast<UINT>(index + 1), view.savedFilters[index].first.c_str());
    }
    RECT rect{};
    if (!GetWindowRect(button ? button : view.window, &rect)) rect = {};
    const auto choice = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN,
        rect.left, rect.bottom, view.window, nullptr);
    DestroyMenu(menu);
    if (view.savedFilters.empty() || choice < 1 ||
        static_cast<std::size_t>(choice) > view.savedFilters.size()) return;
    SetWindowTextW(view.search, view.savedFilters[static_cast<std::size_t>(choice - 1)].second.c_str());
    view.revealed = -1;
    InvalidateRect(view.window, nullptr, FALSE);
}

void LayoutChrome(View& view) {
    const Chrome chrome = ChromeOf(view);
    const bool open = view.chromeOpen;
    if (view.fold) {
        SetWindowTextW(view.fold, open ? L"▴" : L"▾  展开");
        MoveWindow(view.fold, chrome.fold.left, chrome.fold.top,
            std::max(0L, chrome.fold.right - chrome.fold.left),
            std::max(0L, chrome.fold.bottom - chrome.fold.top), TRUE);
        ShowWindow(view.fold, SW_SHOWNA);
    }
    const int height = chrome.buttons.bottom - chrome.buttons.top;
    const int gap = Scale(view, 4);
    std::array<HWND, 7> shownButtons{};
    int shown = 0;
    for (const HWND button : view.actions) {
        if (!button) continue;
        const int id = GetDlgCtrlID(button);
        const bool show = open && (id == newId || id == deleteId || id == multiId || id == filterId || view.org);
        // SW_SHOW would activate the desktop-hosted fence and cover every fence.
        ShowWindow(button, show ? SW_SHOWNA : SW_HIDE);
        if (show && shown < static_cast<int>(shownButtons.size()))
            shownButtons[static_cast<std::size_t>(shown++)] = button;
    }
    const int available = std::max(0, static_cast<int>(chrome.buttons.right - chrome.buttons.left));
    int actionWidth = Scale(view, 60);
    if (shown > 0 && available > 0) {
        const int gaps = gap * std::max(0, shown - 1);
        const int fitted = (available - gaps) / shown;
        if (fitted > 0) actionWidth = std::min(actionWidth, fitted);
    }
    for (int index = 0; index < shown; ++index)
        MoveWindow(shownButtons[static_cast<std::size_t>(index)],
            std::max(0, static_cast<int>(chrome.buttons.right) - (index + 1) * (actionWidth + gap)),
            chrome.buttons.top, actionWidth, height, TRUE);
    if (view.search) {
        ShowWindow(view.search, open ? SW_SHOWNA : SW_HIDE);
        if (open) {
            const int pad = Scale(view, 2);
            MoveWindow(view.search, chrome.search.left + pad, chrome.search.top + pad,
                std::max(0L, chrome.search.right - chrome.search.left - pad * 2),
                std::max(0L, chrome.search.bottom - chrome.search.top - pad * 2), TRUE);
            if (view.host.font)
                SendMessageW(view.search, WM_SETFONT, reinterpret_cast<WPARAM>(view.host.font), FALSE);
            CenterFieldText(view.search);
        }
    }
    if (view.saveFilter) {
        const bool show = open && chrome.save.right - chrome.save.left >= Scale(view, 48);
        ShowWindow(view.saveFilter, show ? SW_SHOWNA : SW_HIDE);
        if (show) MoveWindow(view.saveFilter, chrome.save.left, chrome.save.top,
            chrome.save.right - chrome.save.left, chrome.save.bottom - chrome.save.top, TRUE);
    }
    if (view.help) {
        const bool show = open && chrome.help.right - chrome.help.left > 0;
        ShowWindow(view.help, show ? SW_SHOWNA : SW_HIDE);
        if (show) MoveWindow(view.help, chrome.help.left, chrome.help.top,
            chrome.help.right - chrome.help.left, chrome.help.bottom - chrome.help.top, TRUE);
    }
    if (view.compose) {
        ShowWindow(view.compose, open ? SW_SHOWNA : SW_HIDE);
        if (!open) {
            if (view.clear) ShowWindow(view.clear, SW_HIDE);
            FollowTitlePopup(view);
            InvalidateRect(view.window, nullptr, FALSE);
            return;
        }
        const int cardHeight = chrome.compose.bottom - chrome.compose.top;
        const int editHeight = std::min(std::max(1, cardHeight - Scale(view, 8)), TextHeight(view));
        const int editTop = chrome.compose.top + std::max(0, (cardHeight - editHeight) / 2);
        const int editLeft = chrome.compose.left + Scale(view, 40);
        const int editWidth = std::max(0, static_cast<int>(chrome.compose.right) - Scale(view, 8) - editLeft);
        MoveWindow(view.compose, editLeft, editTop, editWidth, editHeight, TRUE);
        SendMessageW(view.compose, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
            MAKELONG(Scale(view, 2), Scale(view, 2)));
        SetWindowRgn(view.compose, nullptr, TRUE);
        if (view.host.font)
            SendMessageW(view.compose, WM_SETFONT, reinterpret_cast<WPARAM>(view.host.font), FALSE);
        CenterFieldText(view.compose);
    }
    if (view.clear) {
        ShowWindow(view.clear, view.org ? SW_HIDE : SW_SHOWNA);
        MoveWindow(view.clear, chrome.compose.left, chrome.clear, Scale(view, 96), height, TRUE);
    }
    FollowTitlePopup(view);
    InvalidateRect(view.window, nullptr, FALSE);
}

void BeginFieldEdit(View& view, HWND field, bool adds) {
    if (!field) return;
    if (view.titleHost && IsWindow(view.titleHost) && view.titleTarget == field) {
        FocusPopup(view.titleEdit ? view.titleEdit : view.titleHost);
        return;
    }
    if (view.titleHost) CloseTitleEdit(view, true);
    static bool registered = false;
    if (!registered) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = TitleProc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = titleClass;
        registered = RegisterClassW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        if (!registered) return;
    }
    RECT rect{};
    if (!GetWindowRect(field, &rect)) return;
    view.titleTarget = field;
    view.titleAdds = adds;
    view.titleUndo = WindowText(field);
    // No owner. An owned popup would activate the desktop-hosted fence and cover every fence.
    const HWND host = CreateWindowExW(WS_EX_TOOLWINDOW, titleClass, L"",
        WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
        rect.left, rect.top, std::max(1L, rect.right - rect.left), std::max(1L, rect.bottom - rect.top),
        nullptr, nullptr, GetModuleHandleW(nullptr), &view);
    if (!host) {
        view.titleHost = nullptr;
        view.titleEdit = nullptr;
        return;
    }
    FocusPopup(view.titleEdit ? view.titleEdit : host);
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
        view->search = CreateWindowExW(0, L"EDIT", nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_LEFT | ES_MULTILINE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchId)), nullptr, nullptr);
        view->compose = CreateWindowExW(0, L"EDIT", nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_LEFT | ES_MULTILINE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(composeId)), nullptr, nullptr);
        view->clear = CreateWindowExW(0, L"BUTTON", L"清除已完成", WS_CHILD | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(clearId)), nullptr, nullptr);
        view->saveFilter = CreateWindowExW(0, L"BUTTON", L"保存当前筛选", WS_CHILD | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(saveFilterId)), nullptr, nullptr);
        SetWindowSubclass(view->saveFilter, ActionProc, 8, reinterpret_cast<DWORD_PTR>(view));
        SetWindowTheme(view->saveFilter, L"", L"");
        view->help = CreateWindowExW(0, L"BUTTON", L"?", WS_CHILD | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(helpId)), nullptr, nullptr);
        SetWindowSubclass(view->help, ActionProc, 9, reinterpret_cast<DWORD_PTR>(view));
        SetWindowTheme(view->help, L"", L"");
        view->fold = CreateWindowExW(0, L"BUTTON", L"▴", WS_CHILD | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(foldId)), nullptr, nullptr);
        SetWindowSubclass(view->fold, ActionProc, 10, reinterpret_cast<DWORD_PTR>(view));
        SetWindowTheme(view->fold, L"", L"");
        const std::array<std::pair<int, const wchar_t*>, 7> actionLabels{{
            {editId, L"编辑"}, {moveId, L"移动"}, {dateId, L"日期"}, {newId, L"新建"},
            {deleteId, L"删除"}, {multiId, L"多选"}, {filterId, L"筛选"}}};
        for (std::size_t index = 0; index < actionLabels.size(); ++index) {
            view->actions[index] = CreateWindowExW(0, L"BUTTON", actionLabels[index].second,
                WS_CHILD | BS_OWNERDRAW, 0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(actionLabels[index].first)), nullptr, nullptr);
            SetWindowSubclass(view->actions[index], ActionProc, 3, reinterpret_cast<DWORD_PTR>(view));
            SetWindowTheme(view->actions[index], L"", L"");
        }
        if (view->host.font) {
            SendMessageW(view->search, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            SendMessageW(view->compose, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            SendMessageW(view->clear, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            SendMessageW(view->saveFilter, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            SendMessageW(view->help, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            SendMessageW(view->fold, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
            for (const auto button : view->actions)
                SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(view->host.font), FALSE);
        }
        SetWindowSubclass(view->search, FieldProc, 2, reinterpret_cast<DWORD_PTR>(view));
        SetWindowSubclass(view->compose, FieldProc, 6, reinterpret_cast<DWORD_PTR>(view));
        SetWindowSubclass(view->clear, ActionProc, 4, reinterpret_cast<DWORD_PTR>(view));
        if (view->host.fence)
            SetWindowSubclass(view->host.fence, FenceFollowProc, fenceFollowId, reinterpret_cast<DWORD_PTR>(view));
        Load(*view);
        ReadChrome(*view);
        SendMessageW(view->search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(searchCue));
        SendMessageW(view->compose, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"输入标题，按 Enter 新建"));
        // The first size often arrives before these buttons are visible. Place them
        // from what should be shown, or they stay at 0×0 and look missing.
        LayoutChrome(*view);
        return 0;
    }
    case WM_SIZE:
        if (view) LayoutChrome(*view);
        return 0;
    case WM_CTLCOLOREDIT:
        if (view) {
            const HWND field = reinterpret_cast<HWND>(lParam);
            PaintField(*view, field, reinterpret_cast<HDC>(wParam), field == view->compose);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        return 0;
    case WM_DRAWITEM:
        if (view && (reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == clearId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == editId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == moveId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == dateId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == newId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == deleteId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == multiId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == saveFilterId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == helpId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == foldId ||
                     reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)->CtlID == filterId)) {
            const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            const int saved = SaveDC(item.hDC);
            SelectObject(item.hDC, GetStockObject(DC_BRUSH));
            SelectObject(item.hDC, GetStockObject(DC_PEN));
            SetDCBrushColor(item.hDC, view->host.body);
            FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            const bool engaged = item.CtlID == multiId && view->multi;
            COLORREF fill = view->settings.hasButtonFill ? view->settings.buttonFill : RGB(
                std::min(255, GetRValue(view->host.body) + 18),
                std::min(255, GetGValue(view->host.body) + 22),
                std::min(255, GetBValue(view->host.body) + 28));
            COLORREF ink = view->settings.hasButtonText ? view->settings.buttonText : view->host.ink;
            if (engaged) {
                fill = AccentOf(*view);
                const int light = GetRValue(fill) * 3 + GetGValue(fill) * 6 + GetBValue(fill);
                ink = light > 1400 ? RGB(24, 28, 34) : RGB(255, 255, 255);
            }
            SetDCBrushColor(item.hDC, fill);
            SetDCPenColor(item.hDC, fill);
            RoundRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom,
                      Scale(*view, 8), Scale(*view, 8));
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, ink);
            const HFONT font = view->buttonFont ? view->buttonFont : view->host.font;
            if (font) SelectObject(item.hDC, font);
            wchar_t label[32]{};
            GetWindowTextW(item.hwndItem, label, 32);
            RECT text = item.rcItem;
            if (item.CtlID == foldId && !view->chromeOpen) text.left += Scale(*view, 10);
            DrawTextW(item.hDC, label, -1, &text,
                (item.CtlID == foldId && !view->chromeOpen ? DT_LEFT : DT_CENTER) |
                DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            RestoreDC(item.hDC, saved);
            return TRUE;
        }
        return FALSE;
    case WM_COMMAND:
        if (!view) return 0;
        if (LOWORD(wParam) == searchId && HIWORD(wParam) == EN_CHANGE) {
            view->revealed = -1;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (LOWORD(wParam) == clearId && !view->org) {
            std::erase_if(view->items, [](const auto& item) { return item.mark == L'x'; });
            SaveLocal(*view);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (LOWORD(wParam) == newId) {
            ShowVisualEditor(*view, -1);
            return 0;
        }
        if (LOWORD(wParam) == multiId) {
            view->multi = !view->multi;
            for (const auto button : view->actions)
                if (button && GetDlgCtrlID(button) == multiId) InvalidateRect(button, nullptr, FALSE);
            return 0;
        }
        if (LOWORD(wParam) == saveFilterId) {
            SaveCurrentFilter(*view);
            return 0;
        }
        if (LOWORD(wParam) == helpId) {
            ShowSearchHelp(*view);
            return 0;
        }
        if (LOWORD(wParam) == foldId) {
            if (view->titleHost) CloseTitleEdit(*view, true);
            view->chromeOpen = !view->chromeOpen;
            RememberChrome(*view);
            LayoutChrome(*view);
            return 0;
        }
        if (LOWORD(wParam) == filterId) {
            ShowFilterMenu(*view);
            return 0;
        }
        if (LOWORD(wParam) == deleteId) {
            RemoveItems(*view, Targets(*view));
            return 0;
        }
        if ((LOWORD(wParam) == editId || LOWORD(wParam) == moveId || LOWORD(wParam) == dateId) && view->org) {
            const auto indexes = Targets(*view);
            if (indexes.empty()) {
                Report(*view, L"请先点击选择一条待办。");
                return 0;
            }
            if (LOWORD(wParam) == editId) {
                if (indexes.size() != 1) Report(*view, L"一次只能编辑一条。");
                else ShowVisualEditor(*view, VisualOf(*view, indexes[0]));
            } else if (LOWORD(wParam) == moveId) MoveItems(*view, indexes);
            else ShiftDates(*view, indexes);
            return 0;
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (!view) return 0;
        Collect(*view);
        const RECT content = Content(*view);
        const int y = GET_Y_LPARAM(lParam);
        const int x = GET_X_LPARAM(lParam);
        if (y < content.top) return 0;
        if (!OnDesktop(*view)) SetFocus(window);
        const int visual = view->scroll + (y - content.top) / RowHeight(*view);
        if (visual < 0 || visual >= static_cast<int>(view->visible.size())) {
            view->revealed = -1;
            view->picked.clear();
            view->selected = -1;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        const bool extend = view->multi || (wParam & MK_CONTROL) != 0;
        const RECT card = RowCard(*view, visual);
        const RECT chevron = ChevronRect(*view, card);
        if (message == WM_LBUTTONDOWN && PtInRect(&chevron, POINT{x, y})) {
            view->revealed = view->revealed == visual ? -1 : visual;
            view->press = -1;
            view->pressAction = -1;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (message == WM_LBUTTONDOWN && visual == view->revealed) {
            const int action = ActionAt(*view, card, x, y);
            if (action >= 0) {
                view->press = visual;
                view->pressX = x;
                view->sliding = false;
                view->pressAction = action;
                SetCapture(window);
                return 0;
            }
        }
        const RECT box = CheckBox(*view, visual);
        const RECT level = LevelRect(*view, box);
        const RECT twisty = TwistyRect(*view, visual, card);
        const POINT at{x, y};
        if (RowBranch(*view, visual) && (PtInRect(&twisty, at) || PtInRect(&level, at))) {
            if (message == WM_LBUTTONDOWN) {
                const auto key = todo::TreeKey(view->items[view->visible[static_cast<std::size_t>(visual)]]);
                if (!view->opened.erase(key)) view->opened.insert(key);
                view->revealed = -1;
                view->press = -1;
                view->pressAction = -1;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        const int boxRight = view->org ? static_cast<int>(level.left) - 1 : static_cast<int>(box.right) + Scale(*view, 6);
        const auto row = view->visible[static_cast<std::size_t>(visual)];
        if (message == WM_LBUTTONDOWN && x >= box.left - Scale(*view, 6) && x <= boxRight) {
            view->revealed = -1;
            if (!extend) SelectOnly(*view, visual);
            if (view->items[row].plain) InvalidateRect(window, nullptr, FALSE);
            else Toggle(*view, row);
        } else if (message == WM_LBUTTONDBLCLK) {
            view->revealed = -1;
            SelectOnly(*view, visual);
            ShowVisualEditor(*view, visual);
        } else if (message == WM_LBUTTONDOWN && extend) {
            view->revealed = -1;
            TogglePick(*view, visual);
            InvalidateRect(window, nullptr, FALSE);
        } else if (message == WM_LBUTTONDOWN) {
            view->revealed = -1;
            SelectOnly(*view, visual);
            view->press = visual;
            view->pressX = x;
            view->pressY = y;
            view->sliding = false;
            view->dragging = false;
            view->dragOver = -1;
            SetCapture(window);
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (!view) return 0;
        Collect(*view);
        const RECT content = Content(*view);
        const int y = GET_Y_LPARAM(lParam);
        const int x = GET_X_LPARAM(lParam);
        if (y < content.top) return 0;
        if (!OnDesktop(*view)) SetFocus(window);
        const int visual = view->scroll + (y - content.top) / RowHeight(*view);
        if (visual < 0 || visual >= static_cast<int>(view->visible.size())) return 0;
        if (!Picked(*view, view->visible[static_cast<std::size_t>(visual)]))
            SelectOnly(*view, visual);
        else view->selected = visual;
        view->revealed = -1;
        InvalidateRect(window, nullptr, FALSE);
        POINT screen{x, y};
        ClientToScreen(window, &screen);
        const HMENU menu = CreatePopupMenu();
        if (!menu) return 0;
        constexpr UINT editId = 1;
        constexpr UINT moveId = 2;
        constexpr UINT dateId = 3;
        constexpr UINT createId = 4;
        constexpr UINT deleteId = 5;
        AppendMenuW(menu, MF_STRING, createId, L"新建条目…");
        AppendMenuW(menu, MF_STRING, editId, L"编辑条目…");
        if (view->org) {
            AppendMenuW(menu, MF_STRING, moveId, L"移动到父标题…");
            AppendMenuW(menu, MF_STRING, dateId, L"调整日期…");
        }
        AppendMenuW(menu, MF_STRING, deleteId, L"删除条目");
        const auto choice = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY,
            screen.x, screen.y, window, nullptr);
        DestroyMenu(menu);
        if (choice == createId) ShowVisualEditor(*view, -1);
        else if (choice == editId) ShowVisualEditor(*view, visual);
        else if (choice == moveId) MoveItem(*view, visual);
        else if (choice == dateId) ShiftDate(*view, visual);
        else if (choice == deleteId) RemoveItem(*view, visual);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (view && view->press >= 0 && (wParam & MK_LBUTTON)) {
            const int movedX = GET_X_LPARAM(lParam) - view->pressX;
            const int movedY = GET_Y_LPARAM(lParam) - view->pressY;
            if (!view->dragging && !view->sliding && view->org && view->pressAction < 0 &&
                std::abs(movedY) >= Scale(*view, 8) && std::abs(movedY) > std::abs(movedX)) {
                view->dragging = true;
                view->revealed = -1;
            }
            if (view->dragging) {
                Collect(*view);
                const RECT content = Content(*view);
                const int y = GET_Y_LPARAM(lParam);
                int over = -1;
                if (y >= content.top) {
                    const int visual = view->scroll + (y - content.top) / RowHeight(*view);
                    if (visual >= 0 && visual < static_cast<int>(view->visible.size()) && visual != view->press)
                        over = visual;
                }
                if (over != view->dragOver) {
                    view->dragOver = over;
                    InvalidateRect(window, nullptr, FALSE);
                }
            } else if (movedX <= -Scale(*view, 28)) {
                view->revealed = view->press;
                view->sliding = true;
                view->pressAction = -1;
                InvalidateRect(window, nullptr, FALSE);
            } else if (movedX >= Scale(*view, 28) && view->revealed == view->press) {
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
        if (view->dragging) {
            const int from = view->press;
            const int onto = view->dragOver;
            view->press = -1;
            view->pressAction = -1;
            view->sliding = false;
            view->dragging = false;
            view->dragOver = -1;
            InvalidateRect(window, nullptr, FALSE);
            if (onto >= 0) DropAsChild(*view, from, onto);
            return 0;
        }
        if (view->pressAction >= 0 && !view->sliding && view->press >= 0)
            RunSwipe(*view, view->press, view->pressAction);
        view->press = -1;
        view->pressAction = -1;
        view->sliding = false;
        view->dragging = false;
        view->dragOver = -1;
        return 0;
    case WM_MOUSEACTIVATE:
        if (view && OnDesktop(*view)) return MA_NOACTIVATE;
        return DefWindowProcW(window, message, wParam, lParam);
    case WM_MOUSEWHEEL:
        if (!view) return 0;
        view->revealed = -1;
        view->scroll += GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -1 : 1;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (!view) return 0;
        if (wParam == VK_RETURN) Add(*view);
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
            if (view->host.fence)
                RemoveWindowSubclass(view->host.fence, FenceFollowProc, fenceFollowId);
            const HWND title = std::exchange(view->titleHost, nullptr);
            view->titleEdit = nullptr;
            view->titleTarget = nullptr;
            view->titleAdds = false;
            view->titleUndo.clear();
            if (title && title != window) DestroyWindow(title);
            if (view->buttonFont) DeleteObject(view->buttonFont);
            if (view->titleFont) DeleteObject(view->titleFont);
            if (view->fileFont) DeleteObject(view->fileFont);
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
    ApplyButtonFont(*view);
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
