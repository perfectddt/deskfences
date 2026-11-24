#include "fence_files.h"
#include <shlobj.h>
#include <fstream>
#include <iostream>

namespace {
bool Transfer(IDropTarget& target, const std::filesystem::path& source, DWORD keys, DWORD expected) {
    IShellItem* item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(source.c_str(),nullptr,IID_PPV_ARGS(&item)))) return false;
    IDataObject* data = nullptr;
    const auto status = item->BindToHandler(nullptr,BHID_DataObject,IID_PPV_ARGS(&data));
    item->Release();
    if (FAILED(status)) return false;
    DWORD effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    bool passed = SUCCEEDED(target.DragEnter(data,keys | MK_LBUTTON,{},&effect)) && effect == expected;
    effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    passed = passed && SUCCEEDED(target.DragOver(keys | MK_LBUTTON,{},&effect)) && effect == expected;
    effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    passed = passed && SUCCEEDED(target.Drop(data,keys,{},&effect)) && effect == expected;
    data->Release();
    return passed;
}
}
int main() {
    if (FAILED(OleInitialize(nullptr))) return 1;
    const auto root = std::filesystem::current_path()/(L"fence-files-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code error;
    std::filesystem::create_directories(root/L"fence",error);
    const auto moved = root/L"文档.txt";
    const auto reference = root/L"引用.txt";
    std::ofstream(moved) << "new content";
    std::ofstream(reference) << "reference content";
    std::ofstream(root/L"fence"/moved.filename()) << "existing content";
    std::vector<std::filesystem::path> references;
    const auto droppedOnDesktop = root/L"桌面.txt";
    std::filesystem::create_directory(root/L"desktop",error);
    std::ofstream(droppedOnDesktop) << "desktop content";
    bool notice = false;
    auto* target = files::DropTarget(nullptr,[&](const files::Paths& paths,files::DropMode mode) {
        if (mode == files::DropMode::Reference) { references = paths; return true; }
        return files::Move(nullptr,paths,root/(mode == files::DropMode::Desktop ? L"desktop" : L"fence")).complete;
    },[&](bool active,files::DropMode mode) { if (active && mode == files::DropMode::Reference) notice = true; });
    bool passed = target && Transfer(*target,droppedOnDesktop,0,DROPEFFECT_COPY) &&
        std::filesystem::exists(root/L"desktop"/droppedOnDesktop.filename()) &&
        Transfer(*target,moved,files::altModifier,DROPEFFECT_MOVE) && !std::filesystem::exists(moved) &&
        std::filesystem::exists(root/L"fence"/L"文档 (2).txt") &&
        Transfer(*target,reference,MK_CONTROL,DROPEFFECT_COPY) && notice && references.size() == 1 &&
        references.front() == reference && std::filesystem::exists(reference) &&
        !std::filesystem::exists(root/L"fence"/reference.filename());
    const auto restored = files::Move(nullptr,{root/L"fence"/L"文档 (2).txt"},root);
    passed = passed && restored.complete && std::filesystem::exists(root/L"文档 (2).txt");
    std::filesystem::create_directories(root/L"用户目录"/L"桌面"/L"围栏",error);
    const auto nested = files::Move(nullptr,{root/L"用户目录"},root/L"用户目录"/L"桌面"/L"围栏");
    passed = passed && !nested.complete && std::filesystem::exists(root/L"用户目录"/L"桌面");
    const auto sibling = files::Move(nullptr,{root/L"用户目录"},root/L"另一个位置");
    passed = passed && sibling.complete && std::filesystem::exists(root/L"另一个位置"/L"用户目录"/L"桌面") &&
        !std::filesystem::exists(root/L"用户目录");
    if (target) target->Release();
    for (const auto& file : {reference,root/L"文档 (2).txt",root/L"fence"/moved.filename()})
        std::filesystem::remove(file,error);
    std::filesystem::remove(root/L"desktop"/droppedOnDesktop.filename(),error);
    std::filesystem::remove(root/L"desktop",error);
    std::filesystem::remove(root/L"fence",error);
    std::filesystem::remove_all(root/L"另一个位置",error);
    std::filesystem::remove_all(root/L"用户目录",error);
    std::filesystem::remove(root,error);
    OleUninitialize();
    if (!passed) std::cerr << "Default move, Ctrl reference, collision handling or restoration failed.\n";
    return passed ? 0 : 1;
}
