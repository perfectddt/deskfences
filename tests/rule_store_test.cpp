#include "rule_store.h"
#include "layout.h"

#include <windows.h>

#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void Expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

desktop::RuleText Rule(const wchar_t* extensions, const wchar_t* keyword) {
    return {extensions, keyword};
}
}

int main() {
    const auto profile = L"rule-store-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                         std::to_wstring(GetTickCount64());
    const auto directory = std::filesystem::current_path();
    const auto layout = directory / (profile + L".bin");
    const auto folder = directory / (profile + L"-rules");
    const auto cleanup = [&] {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    };
    try {
        const auto documents = Rule(L"pdf,doc", L"");
        const auto pictures = Rule(L"png,jpg", L"");
        Expect(!desktop::SaveRule(layout, documents, L""), "a new rule needs a name");
        Expect(desktop::SaveRule(layout, documents, L"文档"), "save named rule");
        Expect(!desktop::SaveRule(layout, pictures, L"文档"), "reject the same name");
        Expect(!desktop::SaveRule(layout, pictures, L"文档 "), "reject a name that differs only by case");
        Expect(desktop::SaveRule(layout, pictures, L"图片"), "save a second rule");
        auto rules = desktop::SavedRules(layout);
        Expect(rules.size() == 2, "both rules are listed");
        const auto documentsRule = rules.front().name == L"文档" ? rules.front() : rules.back();
        const auto picturesRule = rules.front().name == L"图片" ? rules.front() : rules.back();
        Expect(!desktop::RenameRule(documentsRule, L"图片"), "renaming cannot collide");
        Expect(desktop::RenameRule(documentsRule, L"文档"), "keeping the same name succeeds");
        Expect(desktop::SaveRule(layout, documents, L"资料"), "saving the same conditions renames it");
        rules = desktop::SavedRules(layout);
        Expect(rules.size() == 2, "updating conditions does not add a rule");
        const auto renamed = rules.front().name == L"资料" ? rules.front() : rules.back();
        Expect(desktop::DeleteRule(renamed), "delete moves the rule aside");
        rules = desktop::SavedRules(layout);
        Expect(rules.size() == 1 && rules.front().name == L"图片", "deleted rule leaves the list");
        Expect(desktop::SaveRule(layout, documents, L"资料"), "the freed name can be used again");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        cleanup();
        return 1;
    }
    cleanup();
}
