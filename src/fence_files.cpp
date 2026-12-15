#include "fence_files.h"
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <new>

namespace files {
DropMode ModeForKeys(DWORD keys) {
    if (keys & altModifier) return DropMode::Folder;
    if (keys & MK_CONTROL) return DropMode::Reference;
    return DropMode::Desktop;
}

namespace {
bool Same(const std::filesystem::path& left, const std::filesystem::path& right) {
    return CompareStringOrdinal(left.lexically_normal().c_str(),-1,right.lexically_normal().c_str(),-1,TRUE) == CSTR_EQUAL;
}
std::wstring TrimSeparators(std::wstring path) {
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
    return path;
}
bool Contains(const std::filesystem::path& parent, const std::filesystem::path& child) {
    const auto root = TrimSeparators(parent.lexically_normal().native());
    const auto candidate = child.lexically_normal().native();
    return !root.empty() && candidate.size() > root.size() &&
        (candidate[root.size()] == L'\\' || candidate[root.size()] == L'/') &&
        CompareStringOrdinal(candidate.c_str(),static_cast<int>(root.size()),root.c_str(),-1,TRUE) == CSTR_EQUAL;
}
DWORD Effect(DWORD keys, DWORD allowed) {
    if (keys & MK_RBUTTON) return DROPEFFECT_NONE;
    if (ModeForKeys(keys) == DropMode::Folder) return allowed & DROPEFFECT_MOVE;
    // Keep the source from deleting a file that already lives on the desktop. A drag that only
    // offers a move is one of those files coming back out of a fence, so let it through.
    if ((allowed & DROPEFFECT_COPY) == 0 && (allowed & DROPEFFECT_MOVE)) return DROPEFFECT_MOVE;
    return (allowed & DROPEFFECT_COPY) ? DROPEFFECT_COPY : allowed & DROPEFFECT_LINK;
}
class Target final : public IDropTarget {
public:
    Target(files::Drop receive, Notice notice) : receive_(std::move(receive)), notice_(std::move(notice)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDropTarget) return E_NOINTERFACE;
        *result = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto count = --references_;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL, DWORD* effect) override {
        if (!effect) return E_POINTER;
        FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
        accepted_ = data && data->QueryGetData(&format) == S_OK;
        *effect = accepted_ ? Effect(keys,*effect) : DROPEFFECT_NONE;
        if (notice_) notice_(accepted_,ModeForKeys(keys));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL, DWORD* effect) override {
        if (!effect) return E_POINTER;
        *effect = accepted_ ? Effect(keys,*effect) : DROPEFFECT_NONE;
        if (notice_) notice_(accepted_,ModeForKeys(keys));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        accepted_ = false;
        if (notice_) notice_(false,DropMode::Desktop);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL, DWORD* effect) override {
        if (!effect) return E_POINTER;
        const auto requested = Effect(keys,*effect);
        *effect = DROPEFFECT_NONE;
        accepted_ = false;
        if (notice_) notice_(false,DropMode::Desktop);
        if (!data || !requested) return S_OK;
        FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
        STGMEDIUM medium{};
        const auto status = data->GetData(&format,&medium);
        if (FAILED(status)) return status;
        Paths paths;
        const auto drop = reinterpret_cast<HDROP>(medium.hGlobal);
        const auto count = DragQueryFileW(drop,0xffffffff,nullptr,0);
        for (UINT index = 0; index < count; ++index) {
            const auto length = DragQueryFileW(drop,index,nullptr,0);
            std::wstring path(length + 1,L'\0');
            DragQueryFileW(drop,index,path.data(),length + 1);
            path.resize(length);
            paths.emplace_back(std::move(path));
        }
        ReleaseStgMedium(&medium);
        if (!paths.empty() && receive_(paths,ModeForKeys(keys))) *effect = requested;
        return S_OK;
    }
private:
    ULONG references_ = 1;
    bool accepted_ = false;
    files::Drop receive_;
    Notice notice_;
};
}

MoveResult Move(HWND owner, const Paths& sources, const std::filesystem::path& destination) {
    MoveResult result;
    std::error_code error;
    std::filesystem::create_directories(destination,error);
    if (error) return result;
    IFileOperation* operation = nullptr;
    IShellItem* folder = nullptr;
    auto status = CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&operation));
    if (SUCCEEDED(status)) status = SHCreateItemFromParsingName(destination.c_str(),nullptr,IID_PPV_ARGS(&folder));
    std::vector<std::pair<std::filesystem::path,std::filesystem::path>> pending;
    if (SUCCEEDED(status)) {
        operation->SetOwnerWindow(owner);
        operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMMKDIR);
        for (const auto& source : sources) {
            auto target = destination/source.filename();
            if (Contains(source,destination)) continue;
            if (Same(source,target)) { result.arrived.push_back(source); continue; }
            unsigned suffix = 2;
            while (std::filesystem::exists(target,error) || std::any_of(pending.begin(),pending.end(),
                [&](const auto& item) { return Same(item.second,target); })) {
                target = destination/(source.stem().native() + L" (" + std::to_wstring(suffix++) + L")" + source.extension().native());
            }
            if (error) continue;
            IShellItem* item = nullptr;
            const auto created = SHCreateItemFromParsingName(source.c_str(),nullptr,IID_PPV_ARGS(&item));
            if (SUCCEEDED(created)) {
                const auto queued = operation->MoveItem(item,folder,target.filename().c_str(),nullptr);
                item->Release();
                if (SUCCEEDED(queued)) pending.emplace_back(source,target);
            }
        }
        if (!pending.empty()) operation->PerformOperations();
        for (const auto& [source,target] : pending) {
            error.clear();
            const bool arrived = std::filesystem::exists(target,error) && !error;
            error.clear();
            if (arrived && !std::filesystem::exists(source,error) && !error) {
                result.arrived.push_back(target);
                result.relocated.emplace_back(source,target);
            }
        }
    }
    if (folder) folder->Release();
    if (operation) operation->Release();
    result.complete = result.arrived.size() == sources.size();
    return result;
}

IDropTarget* DropTarget(HWND, Drop receive, Notice notice) {
    return new (std::nothrow) Target(std::move(receive),std::move(notice));
}
}
