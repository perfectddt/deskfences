#include "plugin_store.h"
#include "fence_search.h"

#include <windows.h>

#include <iostream>
#include <stdexcept>

namespace {
std::string Manifest(std::string_view id, unsigned version, std::string_view panel = "text") {
    return "id=" + std::string(id) + "\r\nname=工作便签\r\ndescription=本地文本\r\napi=1\r\nversion=" +
        std::to_string(version) + "\r\npanel=" + std::string(panel) + "\r\n";
}

void Expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void CheckSearch() {
    using namespace plugins;
    constexpr auto path = L"C:\\archive\\季度Report.PDF";
    Expect(SearchName(path) == L"季度Report.PDF" && SearchName(L"C:\\archive\\") == L"archive", "extract filename");
    int queries = 0;
    std::size_t visited = 0;
    const SearchSource source = [&](const SearchVisitor& visit) {
        ++queries;
        for (std::size_t index = 0; index < maxSearchResults + 5; ++index) {
            ++visited;
            if (!visit(SearchName(path), path, L"文档")) break;
        }
    };
    Expect(FindFenceItems(source, L" \u3000").items.empty() && queries == 0, "blank search skips enumeration");
    Expect(FindFenceItems(source, L"archive").items.empty(), "only match project name, not its parent path");
    visited = 0;
    const auto results = FindFenceItems(source, L" 季度report.pdf\u3000");
    Expect(results.limited && results.items.size() == maxSearchResults && visited == maxSearchResults + 1,
           "case-insensitive Unicode query bounds work and result storage");
    Expect(results.items[0].path == path && results.items[0].fence == L"文档", "preserve path and source fence");
}
}

int main() {
    using plugins::InstallResult;
    const auto profile = L"plugin-store-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                         std::to_wstring(GetTickCount64());
    const auto directory = std::filesystem::current_path();
    const auto root = directory / (profile + L"-plugins");
    const plugins::Store store(directory / (profile + L".bin"));
    const auto cleanup = [&root] {
        for (const auto* relative : {L"installed/plugin-work.ini", L"state/plugin-work.enabled",
                                     L"data/plugin-work.txt", L"installed", L"state", L"data", L"."}) {
            std::error_code error;
            std::filesystem::remove(relative[0] == L'.' ? root : root / relative, error);
        }
    };
    try {
        CheckSearch();
        auto manifest = Manifest("work", 1);
        const auto package = plugins::Parse("\xef\xbb\xbf" + manifest);
        Expect(package && package->name == L"工作便签", "UTF-8 BOM and Chinese labels");
        Expect(store.Install(Manifest("notes", 1)) == InstallResult::Success, "notes imports from an external manifest");
        const auto search = Manifest("fence-search", 1, "fence-search");
        const auto bundledSearch = plugins::Parse(search);
        Expect(bundledSearch && bundledSearch->panel == plugins::PanelKind::FenceSearch, "imported search panel");
        Expect(store.Install(search) == InstallResult::Success && store.Uninstall("notes") &&
               store.Uninstall("fence-search"), "imported plugins can be removed");
        Expect(store.Install(Manifest("work", 1, "fence-search")) == InstallResult::Invalid, "external panels stay declarative");
        Expect(store.Install(Manifest("todo", 1, "todo")) == InstallResult::Success, "todo imports as a plugin");
        Expect(store.ModuleFile("todo").filename() == L"plugin-todo.dll", "todo module has its own path");
        Expect(store.Uninstall("todo"), "todo plugin can be removed");
        Expect(store.Install(Manifest("../work", 1)) == InstallResult::Invalid, "invalid ID");
        Expect(store.Install(Manifest("work", 1, "exe")) == InstallResult::Invalid, "unsupported panel");
        auto badApi = manifest;
        badApi.replace(badApi.find("api=1"), 5, "api=2");
        Expect(store.Install(badApi) == InstallResult::Invalid, "unsupported API version");
        Expect(store.Install(manifest) == InstallResult::Success, "install");
        Expect(!store.Enabled("work"), "new plugins default to disabled");
        Expect(store.SetEnabled("work", true) && store.Enabled("work"), "enable plugin");
        const std::wstring text = L"换行\r\n桌面便签\U0001f4cc";
        Expect(store.ReadText("work") == L"", "initial panel is empty");
        Expect(store.ReadNotes("work") == L"", "empty notes stay empty");
        Expect(store.SaveText("work", text) && store.ReadText("work") == text, "UTF-8 text round trip");
        Expect(store.ReadNotes("work") == L" " + text, "plain text opens as one note");
        Expect(!store.SaveNotes("work", L"todo"), "notes need a state marker");
        const std::wstring notes = L" 买牛奶\r\n!交报告\r\nx已归档";
        Expect(store.SaveNotes("work", notes) && store.ReadNotes("work") == notes, "marked notes round trip");
        Expect(store.ReadText("work") == notes, "notes share the text file");
        Expect(store.Install(Manifest("work", 2)) == InstallResult::ConfirmationNeeded, "confirm replacement");
        Expect(store.Install(Manifest("work", 2), true) == InstallResult::Success, "update plugin");
        const auto installed = store.Installed();
        Expect(installed.size() == 1 && installed[0].version == 2, "catalog reads updated version");
        Expect(store.Enabled("work") && store.ReadText("work") == notes, "update preserves state and data");
        Expect(store.Install(manifest, true) == InstallResult::Older, "reject rollback");
        Expect(store.SetEnabled("work", false) && store.ReadText("work") == notes, "disable retains text");
        Expect(store.SetEnabled("work", true) && store.Uninstall("work"), "uninstall enabled plugin");
        Expect(store.Installed().empty() && !store.Enabled("work") && store.ReadText("work") == notes,
               "uninstall removes registration and keeps data");
        Expect(store.Install(manifest) == InstallResult::Success && !store.Enabled("work") &&
               store.ReadText("work") == notes, "reinstall restores text, remains disabled");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        cleanup();
        return 1;
    }
    cleanup();
}
