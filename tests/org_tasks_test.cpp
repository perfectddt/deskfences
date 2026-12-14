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

std::string ReadBytes(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), {});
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

        Write(folder / L"whole.org",
            "* TODO [#A] whole title :工作:\r\n"
            "SCHEDULED: <2026-12-05>\r\n"
            ":PROPERTIES:\r\n:ID: whole-id\r\n:END:\r\n"
            "kept paragraph\r\n"
            "* TODO next headline\r\n");
        const auto whole = orgtasks::ReadFolder(folder, L"file:whole.org title:whole");
        Expect(whole.items.size() == 1, "whole entry query");
        const auto entry = orgtasks::ReadEntry(folder, whole.items[0].anchor);
        Expect(entry && entry->find(L"whole title") != entry->npos && entry->find(L"kept paragraph") != entry->npos &&
               entry->find(L"next headline") == entry->npos, "entry text includes the title and stops at the next headline");
        Expect(entry->find(L"\r\n") != entry->npos,
               "entry text keeps Windows line breaks so an edit box wraps");
        const auto below = orgtasks::TextBelowHeadline(*entry);
        Expect(below.find(L"whole title") == below.npos && below.find(L"SCHEDULED:") == below.npos &&
               below.find(L"kept paragraph") != below.npos && below.find(L":ID: whole-id") != below.npos,
               "saving keeps the notes and drops the headline already shown above");
        Expect(orgtasks::TextBelowHeadline(L"plain note\r\n") == L"plain note", "a note without a headline stays intact");

        // The visual editor shows the headline in the body box. Writing that text back
        // must replace the entry, not leave the old headline behind as a second copy.
        const auto echoed = std::wstring(L"* TODO 第七魔女：我的魔法没有上限\r\n") +
            L"[[file:mainImage/deskfences-0.9.4-colors.png]]";
        Write(folder / L"echo.org",
            "* TODO 第七魔女：我的魔法没有上限\n"
            "[[file:mainImage/deskfences-0.9.4-colors.png]]\n");
        for (int pass = 0; pass < 3; ++pass) {
            const auto found = orgtasks::ReadFolder(folder, L"file:echo.org");
            Expect(found.items.size() == 1, "writing the editor text does not add a headline");
            const auto shown = orgtasks::ReadEntry(folder, found.items[0].anchor);
            Expect(shown.has_value(), "editor can read the entry it is about to save");
            const auto saved = pass == 2 ? orgtasks::TextBelowHeadline(L"* TODO 第七魔女：我的魔法没有上限")
                                          : orgtasks::TextBelowHeadline(pass == 0 ? *shown : echoed);
            orgtasks::Edit again;
            again.title = found.items[0].title;
            again.status = L"TODO";
            again.body = saved;
            Expect(orgtasks::Update(folder, found.items[0].anchor, again) == orgtasks::Result::Ok,
                   "write the editor text back");
        }
        const auto echoedFile = ReadBytes(folder / L"echo.org");
        Expect(echoedFile.find("[[file:") == std::string::npos, "deleting the picture line drops the link");
        Expect(orgtasks::ReadFolder(folder, L"file:echo.org").items.size() == 1,
               "three saves still leave one headline");

        // inbox.org is an Emacs LF file. The editor shows the headline in the body box and
        // the same title in the title field. Each 写回 must replace that one entry. A save that
        // inserts a new headline in front of the untouched original is the reported bug.
        Write(folder / L"inbox.org",
            "* plain heading\n"
            "* TODO \xe7\xac\xac\xe4\xb8\x83\xe9\xad\x94\xe5\xa5\xb3\xef\xbc\x9a\xe6\x88\x91\xe7\x9a\x84\xe9\xad\x94\xe6\xb3\x95\xe6\xb2\xa1\xe6\x9c\x89\xe4\xb8\x8a\xe9\x99\x90\n"
            "[[file:mainImage/deskfences-0.9.4-colors.png]]\n");
        for (int pass = 0; pass < 3; ++pass) {
            const auto found = orgtasks::ReadFolder(folder, L"file:inbox.org title:第七魔女");
            Expect(found.items.size() == 1, "each save still finds one copy of the headline");
            const auto shown = orgtasks::ReadEntry(folder, found.items[0].anchor);
            Expect(shown.has_value(), "the editor can read the inbox entry");
            orgtasks::Edit field;
            field.title = found.items[0].title;
            field.status = L"TODO";
            // The first save is the body box. Later saves are the title field alone, which must
            // keep the notes instead of writing a second headline in front of them.
            if (pass == 0) field.body = orgtasks::TextBelowHeadline(*shown);
            Expect(orgtasks::Update(folder, found.items[0].anchor, field) == orgtasks::Result::Ok,
                   "write the title field and the body box back");
        }
        const auto inboxBytes = ReadBytes(folder / L"inbox.org");
        int copies = 0;
        for (std::size_t at = 0; (at = inboxBytes.find("* TODO", at)) != std::string::npos; at += 6) ++copies;
        Expect(copies == 1, "saving the title field does not leave the original headline behind");
        Expect(inboxBytes.find("[[file:") != std::string::npos,
               "a save that only changes the title keeps the picture line");
        Expect(inboxBytes.find("\r\n") == std::string::npos,
               "writing one entry does not turn the Emacs file into CRLF");
        orgtasks::Edit addedEdit;
        addedEdit.title = L"brand new";
        addedEdit.status = L"TODO";
        addedEdit.body = below;
        Expect(orgtasks::AddEntry(folder, folder / L"inbox.org", addedEdit) == orgtasks::Result::Ok, "add one entry");
        const auto added = orgtasks::ReadFolder(folder, L"file:inbox.org title:brand");
        Expect(added.items.size() == 1, "new entry is readable");
        const auto addedText = orgtasks::ReadEntry(folder, added.items[0].anchor);
        Expect(addedText && addedText->find(L"brand new") != addedText->npos &&
               addedText->find(L"kept paragraph") != addedText->npos &&
               addedText->find(L"whole title") == addedText->npos, "new entry keeps the title and the notes");

        Write(folder / L"tree.org",
            "* 项目\n"
            "** 父标题\n"
            "*** TODO 已有子项\n"
            "** TODO 同级\n"
            "* TODO 要移动\n"
            "** 子层\n");
        const auto tree = orgtasks::ReadFolder(folder, L"file:tree.org");
        Expect(tree.items.size() == 3, "tree file keeps only TODO headlines");
        const auto parents = orgtasks::Headlines(folder, folder / L"tree.org");
        Expect(parents.size() == 6 && parents[1].level == 2 && parents[1].title == L"父标题", "every headline can be a parent");
        orgtasks::MoveTarget underParent;
        underParent.file = folder / L"tree.org";
        underParent.after = parents[1].anchor;
        underParent.asChild = true;
        Expect(orgtasks::Move(folder, tree.items[2].anchor, underParent) == orgtasks::Result::Ok, "move under a parent");
        const auto moved = ReadBytes(folder / L"tree.org");
        Expect(moved.find("** 父标题\n*** TODO 已有子项\n*** TODO 要移动\n**** 子层\n** TODO 同级\n") != moved.npos,
               "moving under a parent deepens the whole subtree");
        orgtasks::Edit childEdit;
        childEdit.title = L"新建子项";
        childEdit.status = L"TODO";
        Expect(orgtasks::AddEntry(folder, folder / L"tree.org", childEdit, parents[1].anchor) == orgtasks::Result::Ok,
               "add under a parent");
        const auto nested = ReadBytes(folder / L"tree.org");
        Expect(nested.find("**** 子层\n*** TODO 新建子项\n** TODO 同级\n") != nested.npos,
               "a child is inserted at the end of its parent");
        const auto placed = orgtasks::ReadFolder(folder, L"file:tree.org title:要移动");
        orgtasks::MoveTarget fileEnd;
        fileEnd.file = folder / L"tree.org";
        Expect(placed.items.size() == 1 &&
               orgtasks::Move(folder, placed.items[0].anchor, fileEnd) == orgtasks::Result::Ok,
               "move to the file end");
        const auto restored = ReadBytes(folder / L"tree.org");
        Expect(restored.find("*** TODO 要移动\n**** 子层\n") != restored.npos,
               "appending to a file keeps the original headline levels");

        // The level and the parent of an entry come from the headlines around it. A checkbox
        // is one level below the headline it is under, and that headline is its parent.
        Write(folder / L"levels.org",
            "- [ ] 文件顶\n"
            "* TODO 顶层\n"
            "* 工作\n"
            "** 项目甲\n"
            "*** TODO 甲的一步\n"
            "** TODO 项目乙 :work:\n"
            "- [ ] 乙的清单\n"
            "* none 标题\n"
            "** TODO 英文\n");
        const auto count = [&](std::wstring_view filter) {
            return orgtasks::ReadFolder(folder, L"file:levels.org " + std::wstring(filter)).items.size();
        };
        Expect(count(L"level:1") == 2 && count(L"level:2") == 2 && count(L"level:3") == 2 && count(L"level:4") == 0,
               "level: takes the headline level");
        Expect(count(L"level:>=3") == 2 && count(L"level:>1") == 4 && count(L"level:<=2") == 4 &&
               count(L"level:<2") == 2 && count(L"level:2..3") == 4 && count(L"level:x") == 0,
               "level: accepts comparisons and ranges");
        // "none 标题" is a parent like any other: only an entry with no headline above it is "none".
        Expect(count(L"parent:none") == 2 && count(L"parent:工作") == 1 && count(L"parent:项目") == 2 &&
               count(L"parent:项目乙") == 1, "parent: takes the entries under a headline");
        Expect(count(L"under:工作") == 3 && count(L"under:none") == 2 &&
               count(L"level:2 parent:工作") == 1 && count(L"level:3 parent:工作") == 0,
               "under: takes every headline above, and the fields combine");
        const auto loaded = orgtasks::ReadFolder(folder, L"file:levels.org");
        const orgtasks::Matcher matcher(L"level:3 under:工作");
        int narrowed = 0;
        for (const auto& item : loaded.items) if (matcher.Matches(item)) ++narrowed;
        Expect(narrowed == 2 && loaded.items.size() == 6, "a parsed query narrows a loaded list again");
        Expect(loaded.items[2].level == 3 && loaded.items[2].ancestors.size() == 2 &&
               loaded.items[2].ancestors.front() == L"项目甲" && loaded.items[4].checkbox &&
               loaded.items[4].level == 3 && loaded.items[4].ancestors.front() == L"项目乙",
               "an entry keeps its level and the headlines above it");
        const auto withPlain = orgtasks::ReadFolder(folder, L"file:levels.org", true);
        Expect(withPlain.items.size() == 9 && withPlain.items[2].plain && withPlain.items[2].title == L"工作" &&
               withPlain.items[2].status.empty() && withPlain.items[3].plain &&
               withPlain.items[4].ancestors.front() == L"项目甲",
               "a plain headline is a row when the read asks for one");
        orgtasks::Edit kept;
        kept.title = L"工作改名";
        kept.plain = true;
        Expect(orgtasks::Update(folder, withPlain.items[2].anchor, kept) == orgtasks::Result::Ok, "rename a plain headline");
        const auto renamed = ReadBytes(folder / L"levels.org");
        Expect(renamed.find("* 工作改名\n") != renamed.npos && renamed.find("* TODO 工作") == renamed.npos,
               "saving a plain headline does not add TODO");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        cleanup();
        return 1;
    }
    cleanup();
}
