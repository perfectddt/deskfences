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
        Expect(noImageParsed && noImageParsed->imageFolder.empty(), "legacy settings have empty image folder");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
