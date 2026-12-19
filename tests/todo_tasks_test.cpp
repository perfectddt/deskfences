#include "todo_tasks.h"

#include <windows.h>

#include <iostream>
#include <stdexcept>

namespace {
void Expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    try {
        const auto stored = L" 买牛奶\r\n!@8交报告\r\nx1已归档";
        const auto items = todo::ParseLocal(stored);
        Expect(items.size() == 3 && items[1].mark == L'!' && items[1].today && items[1].color == 8 &&
               items[2].mark == L'x' && items[2].color == 1, "local marks, today and colors");
        Expect(todo::SerializeLocal(items) == stored, "local tasks round trip");
        Expect(todo::Count(items, todo::View::All) == 3 && todo::Count(items, todo::View::Today) == 1 &&
               todo::Count(items, todo::View::Important) == 1 && todo::Count(items, todo::View::Done) == 1,
               "all view keeps finished tasks, other views stay separate");
        orgtasks::ReadResult read;
        orgtasks::Item source;
        source.title = L"子项";
        source.status = L"TODO";
        source.level = 3;
        source.ancestors = {L"父标题", L"顶层"};
        read.items.push_back(source);
        const auto carried = todo::ToOrg(todo::FromOrg(read).front());
        Expect(carried.level == 3 && carried.ancestors.size() == 2 && carried.ancestors.front() == L"父标题",
               "the level and the headlines above survive the plugin's item");
        todo::Item top;
        top.text = L"顶层";
        top.level = 1;
        top.path = L"a.org";
        top.anchor = 1;
        todo::Item mid;
        mid.text = L"子";
        mid.level = 2;
        mid.path = L"a.org";
        mid.anchor = 2;
        mid.ancestors = {L"顶层"};
        todo::Item leaf;
        leaf.text = L"孙";
        leaf.level = 3;
        leaf.path = L"a.org";
        leaf.anchor = 3;
        leaf.ancestors = {L"子", L"顶层"};
        todo::Item other;
        other.text = L"别的";
        other.level = 1;
        other.path = L"b.org";
        other.anchor = 1;
        const std::vector<todo::Item> tree{top, mid, leaf, other};
        const auto places = todo::PlaceTree(tree, {0, 1, 2, 3});
        Expect(places.size() == 4 && places[0].parent == -1 && places[0].branch && places[0].depth == 0 &&
               places[1].parent == 0 && places[1].branch && places[1].depth == 1 &&
               places[2].parent == 1 && !places[2].branch && places[2].depth == 2 &&
               places[3].parent == -1 && !places[3].branch,
               "a task hangs under the task above it, and another file stays a root");
        todo::Item heading;
        heading.text = L"项目甲";
        heading.level = 2;
        heading.path = L"a.org";
        heading.anchor = 6;
        heading.ancestors = {L"顶层"};
        heading.plain = true;
        todo::Item underIt = leaf;
        underIt.text = L"甲下";
        underIt.ancestors = {L"项目甲", L"顶层"};
        const std::vector<todo::Item> withHeading{top, heading, underIt};
        const auto underHeading = todo::PlaceTree(withHeading, {0, 1, 2});
        Expect(underHeading[2].parent == 1 && underHeading[1].parent == 0 && underHeading[1].branch,
               "a plain headline in the list is the parent of the task under it");
        todo::Item again = top;
        again.anchor = 4;
        todo::Item againChild = mid;
        againChild.anchor = 5;
        const std::vector<todo::Item> repeated{top, mid, again, againChild};
        const auto repeatedPlaces = todo::PlaceTree(repeated, {0, 1, 2, 3});
        Expect(repeatedPlaces[3].parent == 2 && repeatedPlaces[1].parent == 0,
               "a repeated heading keeps the child that actually sits under it");
        todo::Item aside = leaf;
        aside.text = L"甲";
        aside.ancestors = {L"项目甲", L"工作"};
        const std::vector<todo::Item> split{top, aside};
        Expect(todo::PlaceTree(split, {0, 1})[1].parent == -1,
               "a task under a different heading does not borrow an earlier task");
        Expect(todo::TreeKey(top) != todo::TreeKey(again) && todo::TreeKey(mid) == todo::TreeKey(mid),
               "the open-row key keeps two copies of a heading apart");

        todo::Settings settings;
        settings.enabled = true;
        settings.orgFolder = L"D:\\notes";
        settings.filter = L"";
        settings.colors[0] = RGB(1, 2, 3);
        settings.colors[3] = RGB(4, 5, 6);
        const auto text = todo::SerializeSettings(settings);
        const auto parsed = todo::ParseSettings(text);
        Expect(parsed && parsed->enabled && parsed->orgFolder == settings.orgFolder && parsed->filter.empty() &&
               parsed->colors[0] == settings.colors[0] && parsed->colors[3] == settings.colors[3],
               "empty filter and marker colors round trip");
        Expect(!todo::ParseSettings(L"1\r\nD:\\notes\r\nstatus:TODO\r\nnot-a-color"), "reject a broken marker color");
        Expect(std::wstring(todo::MarkerName(7)) == L"重要" && todo::MarkerName(8)[0] == L'\0', "marker names");
        todo::Item marked;
        marked.color = 4;
        Expect(todo::MarkerColor(*parsed, marked) == settings.colors[3], "marker color follows the saved palette");

        // body round trips through base64; entries without a tab stay empty (legacy rows).
        todo::Item withBody;
        withBody.text = L"带备注";
        withBody.body = L"第一行\r\n第二行 [[file:a.png]]\r\n中文 emoji 😀";
        const auto bodyStored = todo::SerializeLocal({withBody});
        const auto bodyParsed = todo::ParseLocal(bodyStored);
        Expect(bodyParsed.size() == 1 && bodyParsed[0].text == L"带备注" && bodyParsed[0].body == withBody.body,
               "local body survives base64 round trip");
        Expect(bodyStored.find(L'\r', withBody.text.size()) == std::wstring::npos,
               "serialized body does not leak newlines");
        const auto legacy = todo::ParseLocal(L" 旧格式没有备注");
        Expect(legacy.size() == 1 && legacy[0].body.empty(), "legacy rows read as empty body");

        // imageFolder persists through settings, empty by default.
        todo::Settings withImages = settings;
        withImages.imageFolder = L"D:\\notes\\attachments";
        const auto imageText = todo::SerializeSettings(withImages);
        const auto imageParsed = todo::ParseSettings(imageText);
        Expect(imageParsed && imageParsed->imageFolder == withImages.imageFolder, "image folder round trip");
        const auto noImageParsed = todo::ParseSettings(text);
        Expect(noImageParsed && noImageParsed->imageFolder.empty() && noImageParsed->externalCommand.empty(),
               "legacy settings have empty image folder and no external command");
        withImages.externalCommand = L"code -g \"{file}:{line}\"";
        const auto commandParsed = todo::ParseSettings(todo::SerializeSettings(withImages));
        Expect(commandParsed && commandParsed->externalCommand == withImages.externalCommand &&
               commandParsed->imageFolder == withImages.imageFolder, "external command round trip");
        Expect(todo::ExpandExternalCommand(L"emacsclient -n +{line} \"{file}\"", L"D:\\notes\\a.org", 12) ==
               L"emacsclient -n +12 \"D:\\notes\\a.org\"", "placeholders jump to the org line");
        Expect(todo::ExpandExternalCommand(L"code -g", L"D:\\notes\\a.org", 4) ==
               L"code -g \"D:\\notes\\a.org:4\"", "a bare command still receives the location");
        withImages.hasButtonFill = true;
        withImages.buttonFill = RGB(10, 20, 30);
        withImages.buttonFont = L"Consolas";
        const auto buttonParsed = todo::ParseSettings(todo::SerializeSettings(withImages));
        Expect(buttonParsed && buttonParsed->hasButtonFill && buttonParsed->buttonFill == RGB(10, 20, 30) &&
               !buttonParsed->hasButtonText && buttonParsed->buttonFont == L"Consolas" &&
               buttonParsed->externalCommand == withImages.externalCommand, "button color and font round trip");
        Expect(!buttonParsed->placeUsesLast && buttonParsed->defaultFile.empty() && buttonParsed->defaultParent.empty() &&
               buttonParsed->lastFile.empty() && buttonParsed->lastParent.empty(), "older settings start at the top of inbox");
        withImages.placeUsesLast = true;
        withImages.defaultFile = L"inbox.org";
        withImages.defaultParent = todo::PlaceParentKey(2, L"父标题");
        withImages.lastFile = L"work\\today.org";
        withImages.lastParent = todo::PlaceParentKey(1, L"今天");
        const auto placed = todo::ParseSettings(todo::SerializeSettings(withImages));
        Expect(placed && placed->placeUsesLast && placed->defaultFile == L"inbox.org" &&
               placed->defaultParent == withImages.defaultParent && placed->lastFile == withImages.lastFile &&
               placed->lastParent == withImages.lastParent && !placed->plainHeadlines,
               "default and last placement round trip, and older settings skip plain headlines");
        withImages.plainHeadlines = true;
        const auto plain = todo::ParseSettings(todo::SerializeSettings(withImages));
        Expect(plain && plain->plainHeadlines && plain->fileFont == todo::kDefaultFileFont && !plain->fileBold &&
               !plain->hasFileColor && plain->titleFont.empty() && !plain->titleBold,
               "plain headlines round trip, and a file name stays SimHei until it is styled");
        withImages.titleFont = L"微软雅黑";
        withImages.titleBold = true;
        withImages.hasTitleColor = true;
        withImages.titleColor = RGB(20, 30, 40);
        withImages.fileFont = L"黑体";
        withImages.fileBold = false;
        withImages.hasFileColor = true;
        withImages.fileColor = RGB(140, 140, 140);
        const auto styled = todo::ParseSettings(todo::SerializeSettings(withImages));
        Expect(styled && styled->titleFont == L"微软雅黑" && styled->titleBold && styled->hasTitleColor &&
               styled->titleColor == RGB(20, 30, 40) && styled->fileFont == L"黑体" && !styled->fileBold &&
               styled->hasFileColor && styled->fileColor == RGB(140, 140, 140),
               "title and file name styles round trip");
        const auto unstyled = todo::ParseSettings(text);
        Expect(unstyled && unstyled->fileFont == todo::kDefaultFileFont && !unstyled->hasFileColor &&
               unstyled->titleFont.empty(), "older settings keep the gray SimHei file name");
        int level = 0;
        std::wstring title;
        Expect(todo::ParsePlaceParent(placed->lastParent, level, title) && level == 1 && title == L"今天",
               "a remembered parent keeps its level and title");
        Expect(todo::ParentFromLabel(L"　H3 · 子项", level, title) && level == 3 && title == L"子项",
               "a parent list label becomes a level and title");
        Expect(todo::ActivePlace(*placed).file == L"work\\today.org", "last placement wins when it is selected");
        auto remembered = *placed;
        remembered.lastFile.clear();
        Expect(todo::ActivePlace(remembered).file.empty() && todo::ActivePlace(remembered).parent == withImages.lastParent,
               "a remembered inbox still counts as the last place");
        remembered.placeUsesLast = false;
        Expect(todo::ActivePlace(remembered).file == L"inbox.org" && todo::ActivePlace(remembered).parent == withImages.defaultParent,
               "a fixed placement ignores the remembered one");
        Expect(!todo::ValidPlaceFile(L"../outside.org") && !todo::ValidPlaceFile(L"C:\\notes.org") &&
               todo::ValidPlaceFile(L"work\\today.org"), "placement files stay inside the Org folder");

        const auto pictures = todo::ImageLinks(
            L"* TODO \u7b2c\u4e03\u9b54\u5973\r\n[[file:mainImage/deskfences-0.9.4-colors.png]]\r\n[[file:note.org]]\r\nsee [[file:a.JPEG][\u56fe]] here");
        Expect(pictures.size() == 2 && pictures[0].link == L"mainImage/deskfences-0.9.4-colors.png" &&
               pictures[1].link == L"a.JPEG", "picture links ignore other files and keep a label's path");
        const auto kept = todo::WithoutImageLink(
            L"* TODO \u7b2c\u4e03\u9b54\u5973\r\n[[file:mainImage/deskfences-0.9.4-colors.png]]", 0);
        Expect(kept == L"* TODO \u7b2c\u4e03\u9b54\u5973", "a picture that has its own line is removed with that line");
        const auto described = todo::WithoutImageLink(L"[[file:a.png][\u56fe]]\r\nkeep", 0);
        Expect(described == L"keep", "a labeled picture line is removed, and the next line stays");
        const auto second = todo::WithoutImageLink(L"[[file:a.png]]\r\n[[file:b.jpg]]", 1);
        Expect(second == L"[[file:a.png]]", "only the chosen picture is removed");
        Expect(todo::WithoutImageLink(L"see [[file:a.png]] here", 0) == L"see  here", "an inline picture leaves the sentence");
        Expect(todo::WithoutImageLink(L"[[file:a.png]]", 3) == L"[[file:a.png]]", "a missing picture index changes nothing");
        Expect(todo::ImageLinks(L"[[file:notes.txt]]").empty(), "a text file is not a picture");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
