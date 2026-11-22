#include "portal_drop.h"

#include <ole2.h>
#include <shlobj.h>

#include <fstream>
#include <iostream>
#include <iterator>

namespace {
bool Transfer(IDropTarget& target, const std::filesystem::path& source, DWORD keys, DWORD expected) {
    IShellItem* item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(source.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
        return false;
    }
    IDataObject* data = nullptr;
    const HRESULT bound = item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
    item->Release();
    if (FAILED(bound)) {
        return false;
    }

    POINTL point{};
    constexpr DWORD allowed = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    DWORD effect = allowed;
    const HRESULT entered = target.DragEnter(data, keys | MK_LBUTTON, point, &effect);
    bool passed = SUCCEEDED(entered) && effect == expected;
    if (passed) {
        effect = allowed;
        passed = SUCCEEDED(target.Drop(data, keys, point, &effect));
        if (expected == DROPEFFECT_NONE) {
            passed = passed && effect == DROPEFFECT_NONE;
        }
    } else {
        target.DragLeave();
    }
    data->Release();
    return passed;
}

bool HasContents(const std::filesystem::path& file, const char* expected) {
    std::ifstream input(file);
    return std::string(std::istreambuf_iterator<char>(input), {}) == expected;
}
}

int main() {
    if (FAILED(OleInitialize(nullptr))) {
        return 1;
    }
    const auto root = std::filesystem::current_path() /
        (L"portal-drop-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code error;
    if (!std::filesystem::create_directory(root, error)) {
        OleUninitialize();
        return 1;
    }
    auto destination = std::make_shared<std::filesystem::path>(root / L"destination");
    const bool created = std::filesystem::create_directory(*destination, error);
    const auto copy = root / L"copy.txt";
    const auto move = root / L"move.txt";
    std::ofstream(copy) << "copy";
    std::ofstream(move) << "move";

    auto* target = portal::CreateDropTarget(nullptr, destination);
    bool passed = false;
    if (target && created) {
        passed = Transfer(*target, move, MK_CONTROL | MK_SHIFT, DROPEFFECT_NONE) &&
                 HasContents(move, "move") && !std::filesystem::exists(*destination / move.filename()) &&
                 Transfer(*target, copy, MK_CONTROL, DROPEFFECT_LINK) &&
                 HasContents(copy, "copy") && !std::filesystem::exists(*destination / copy.filename()) &&
                 Transfer(*target, move, 0, DROPEFFECT_MOVE) &&
                 !std::filesystem::exists(move) && HasContents(*destination / move.filename(), "move");
    }
    bool linked = false;
    for (const auto& entry : std::filesystem::directory_iterator(*destination,error)) {
        if (entry.path().extension() != L".lnk") continue;
        IShellLinkW* link = nullptr;
        IPersistFile* persist = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) {
            if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&persist)))) {
                wchar_t path[32768]{};
                if (SUCCEEDED(persist->Load(entry.path().c_str(),STGM_READ)) && SUCCEEDED(link->GetPath(path,32768,nullptr,SLGP_RAWPATH)))
                    linked = std::filesystem::path(path) == copy;
                persist->Release();
            }
            link->Release();
        }
        std::filesystem::remove(entry.path(),error);
    }
    passed = passed && linked;
    if (target) {
        target->Release();
    }
    for (const auto& file : {copy, move, *destination / copy.filename(), *destination / move.filename()}) {
        std::filesystem::remove(file, error);
    }
    std::filesystem::remove(*destination, error);
    std::filesystem::remove(root, error);
    OleUninitialize();
    if (!passed) {
        std::cerr << "Shell drop did not produce the expected copy, move, or rejection.\n";
    }
    return passed ? 0 : 1;
}
