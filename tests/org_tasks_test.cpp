#include "org_tasks.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void Expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void Write(const std::filesystem::path& file, std::string_view text) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!output) throw std::runtime_error("write org");
}
}

int main() {
    const auto folder = std::filesystem::current_path() /
        (L"org-tasks-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const auto cleanup = [&] {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    };
    try {
        std::filesystem::create_directories(folder / L"inbox");
        SYSTEMTIME time{};
        GetLocalTime(&time);
        char today[16]{};
        sprintf_s(today, "%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
        const auto sample = std::string("* TODO [#A] \xe4\xbb\x8a\xe5\xa4\xa9\xe4\xbb\xbb\xe5\x8a\xa1 :\xe5\xb7\xa5\xe4\xbd\x9c:\r\n") +
            "DEADLINE: <" + today + " Tue>\r\n" +
            "** NEXT \xe6\x98\x8e\xe5\xa4\xa9\xe4\xbb\xbb\xe5\x8a\xa1\r\nDEADLINE: <2099-01-01 Fri>\r\n" +
            "** DONE \xe5\xb7\xb2\xe5\xae\x8c\xe6\x88\x90\r\n- [ ] \xe5\xa4\x8d\xe9\x80\x89\xe6\xa1\x86\r\n- [x] \xe5\xb7\xb2\xe5\x8b\xbe\xe9\x80\x89\r\n";
        Write(folder / L"inbox" / L"sample.org", sample);
        Write(folder / L"notes.txt", "not org");
        const auto all = orgtasks::ReadFolder(folder, {});
        Expect(all.items.size() == 5 && !all.limited, "read headlines and checkboxes");
        const auto open = orgtasks::ReadFolder(folder, L"status:TODO");
        Expect(open.items.size() == 2, "status filter keeps matching headlines and checkboxes");
        const auto due = orgtasks::ReadFolder(folder, L"deadline:today");
        Expect(due.items.size() == 1 && due.items[0].today && due.items[0].priority == L'A',
               "deadline today keeps the priority");
        const auto tagged = orgtasks::ReadFolder(folder, L"tag:\u5de5\u4f5c");
        Expect(tagged.items.size() == 1, "tag filter");
        const auto named = orgtasks::ReadFolder(folder, L"file:sample -\u660e\u5929");
        Expect(named.items.size() == 4, "file filter and excluded word");
        Expect(orgtasks::ReadFolder(folder / L"missing", {}).missing, "missing folder");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        cleanup();
        return 1;
    }
    cleanup();
}
