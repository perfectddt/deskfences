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
        Expect(all.items[0].anchor != 0 && all.items[0].deadline.size() == 10, "task keeps its location and deadline");
        Expect(orgtasks::ReadFolder(folder, L"\"今天任务\"").items.size() == 1, "quoted phrase");
        Expect(orgtasks::ReadFolder(folder, L"TODO | NEXT").items.size() >= 2, "status words joined by or");
        Expect(orgtasks::ReadFolder(folder, L"file:all").items.size() ==
               orgtasks::ReadFolder(folder, {}).items.size(), "file:all keeps every file");
        orgtasks::Edit edit;
        edit.title = L"changed";
        edit.status = L"DONE";
        edit.priority = L'B';
        edit.tags = {L"work"};
        Expect(orgtasks::Update(folder, all.items[0].anchor, edit) == orgtasks::Result::Ok, "update headline");
        const auto updated = orgtasks::ReadFolder(folder, L"status:DONE");
        Expect(!updated.items.empty() && updated.items[0].title == L"changed" &&
               updated.items[0].priority == L'B', "updated headline is readable");
        const auto created = folder / L"inbox" / L"added.org";
        Expect(orgtasks::Add(folder, created, L"one\nanother") == orgtasks::Result::Ok, "add headlines");
        Expect(orgtasks::ReadFolder(folder, L"file:added").items.size() == 2, "added headlines are readable");
        const auto before = orgtasks::ReadFolder(folder, {});
        Expect(orgtasks::Remove(folder, before.items[0].anchor) == orgtasks::Result::Ok, "remove subtree");
        Expect(orgtasks::ReadFolder(folder, {}).items.size() + 1 == before.items.size(), "removed task is gone");
        Expect(orgtasks::ReadFolder(folder, L"status:NEXT").items.size() == 1, "editing a parent keeps its child");
        Expect(std::filesystem::exists(folder / L"orglist-trash.json"), "recycle record exists");
        Expect(orgtasks::ReadFolder(folder, {}).items.size() ==
               orgtasks::ReadFolder(folder, L"  \t").items.size(), "blank filter reads every task");
        Expect(orgtasks::ReadFolder(folder / L"missing", {}).missing, "missing folder");

        Write(folder / L"body.org",
            "* TODO with body\r\n"
            "SCHEDULED: <2026-12-05 Sat>\r\n"
            ":PROPERTIES:\r\n"
            ":ID: keep-me\r\n"
            ":END:\r\n"
            "first paragraph\r\n"
            "second line with [[file:a.png]]\r\n"
            "* TODO no body\r\n"
            "** TODO child entry\r\n");
        const auto bodyAll = orgtasks::ReadFolder(folder, L"file:body.org");
        Expect(bodyAll.items.size() == 3, "body file parses three headlines");
        const auto withBody = orgtasks::ReadBody(folder, bodyAll.items[0].anchor);
        Expect(withBody.has_value(), "read body for first headline");
        Expect(withBody->find(L"first paragraph") != std::wstring::npos &&
               withBody->find(L"second line") != std::wstring::npos,
               "body contains paragraphs");
        Expect(withBody->find(L":PROPERTIES:") != std::wstring::npos &&
               withBody->find(L"keep-me") != std::wstring::npos,
               "body keeps the properties drawer verbatim");
        Expect(withBody->find(L"TODO no body") == std::wstring::npos,
               "body stops at the next headline");
        const auto noBody = orgtasks::ReadBody(folder, bodyAll.items[1].anchor);
        Expect(noBody.has_value() && noBody->find(L"child entry") != std::wstring::npos,
               "headline without planning still yields its subtree as body");
        orgtasks::Edit bodyEdit;
        bodyEdit.title = L"with body";
        bodyEdit.status = L"TODO";
        bodyEdit.body = std::wstring(L":PROPERTIES:\r\n:ID: keep-me\r\n:END:\r\nrewritten body\r\n");
        Expect(orgtasks::Update(folder, bodyAll.items[0].anchor, bodyEdit) == orgtasks::Result::Ok,
               "update with replacement body");
        const auto rewritten = orgtasks::ReadBody(folder, bodyAll.items[0].anchor);
        Expect(rewritten.has_value() && rewritten->find(L"rewritten body") != std::wstring::npos &&
               rewritten->find(L"first paragraph") == std::wstring::npos,
               "body replaced");
        Expect(rewritten->find(L"keep-me") != std::wstring::npos, "drawer kept through rewrite");
        orgtasks::Edit clearBody;
        clearBody.title = L"with body";
        clearBody.status = L"TODO";
        clearBody.body = std::wstring();
        Expect(orgtasks::Update(folder, bodyAll.items[0].anchor, clearBody) == orgtasks::Result::Ok,
               "clear body");
        const auto cleared = orgtasks::ReadBody(folder, bodyAll.items[0].anchor);
        Expect(cleared.has_value() && cleared->empty(), "body cleared");
        const auto afterClear = orgtasks::ReadFolder(folder, L"file:body.org");
        Expect(afterClear.items.size() == 3, "clearing body keeps sibling headlines");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        cleanup();
        return 1;
    }
    cleanup();
}
