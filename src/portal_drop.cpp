#include "portal_drop.h"

#include <ole2.h>
#include <shlobj.h>

#include <new>

namespace portal {
namespace {
struct ReleaseTarget {
    void operator()(IDropTarget* target) const { target->Release(); }
};

DWORD RequestedEffect(DWORD keys, DWORD allowed) {
    const DWORD modifiers = keys & (MK_CONTROL | MK_SHIFT);
    if (modifiers == (MK_CONTROL | MK_SHIFT) || (keys & MK_RBUTTON)) {
        return DROPEFFECT_NONE;
    }
    return allowed & (modifiers == MK_CONTROL ? DROPEFFECT_LINK : DROPEFFECT_MOVE);
}

DWORD ShellKeys(DWORD keys, DWORD requested) {
    keys &= ~(MK_CONTROL | MK_SHIFT);
    if (requested == DROPEFFECT_LINK) return keys | MK_CONTROL | MK_SHIFT;
    return keys | (requested == DROPEFFECT_MOVE ? MK_SHIFT : MK_CONTROL);
}

class FolderDropTarget final : public IDropTarget {
public:
    FolderDropTarget(HWND owner, std::shared_ptr<const std::filesystem::path> folder)
        : owner_(owner), folder_(std::move(folder)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result) {
            return E_POINTER;
        }
        *result = nullptr;
        if (!IsEqualIID(id, IID_IUnknown) && !IsEqualIID(id, IID_IDropTarget)) {
            return E_NOINTERFACE;
        }
        *result = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --references_;
        if (remaining == 0) {
            delete this;
        }
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override {
        if (!effect) {
            return E_POINTER;
        }
        EndDrag();
        FORMATETC fileDrop{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        if (folder_->empty() || !data || data->QueryGetData(&fileDrop) != S_OK) {
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        try {
            destination_ = *folder_;
        } catch (const std::bad_alloc&) {
            *effect = DROPEFFECT_NONE;
            return E_OUTOFMEMORY;
        }

        IShellItem* item = nullptr;
        IDropTarget* target = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(destination_.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            IShellFolder* folder = nullptr;
            if (SUCCEEDED(item->BindToHandler(nullptr, BHID_SFObject, IID_PPV_ARGS(&folder)))) {
                folder->CreateViewObject(owner_, IID_PPV_ARGS(&target));
                folder->Release();
            }
            item->Release();
        }
        target_.reset(target);
        const auto requested = RequestedEffect(keys, *effect);
        *effect = requested;
        if (!target_) {
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        const auto result = target_->DragEnter(data, ShellKeys(keys, requested), point, effect);
        *effect = SUCCEEDED(result) ? *effect & requested : DROPEFFECT_NONE;
        return result;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL point, DWORD* effect) override {
        if (!effect) {
            return E_POINTER;
        }
        if (!target_ || destination_ != *folder_) {
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        const auto requested = RequestedEffect(keys, *effect);
        *effect = requested;
        const auto result = target_->DragOver(ShellKeys(keys, requested), point, effect);
        *effect = SUCCEEDED(result) ? *effect & requested : DROPEFFECT_NONE;
        return result;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override {
        EndDrag();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override {
        if (!effect) {
            return E_POINTER;
        }
        const auto requested = RequestedEffect(keys, *effect);
        *effect = DROPEFFECT_NONE;
        if (!data || !target_ || destination_ != *folder_ || requested == DROPEFFECT_NONE) {
            EndDrag();
            return S_OK;
        }
        auto target = std::move(target_);
        *effect = requested;
        // Let the Shell report the performed effect to the source, including optimized moves.
        const auto result = target->Drop(data, ShellKeys(keys, requested), point, effect);
        if (FAILED(result)) {
            *effect = DROPEFFECT_NONE;
        }
        return result;
    }

private:
    void EndDrag() {
        auto target = std::move(target_);
        if (target) {
            target->DragLeave();
        }
        destination_.clear();
    }

    ULONG references_ = 1;
    HWND owner_;
    std::shared_ptr<const std::filesystem::path> folder_;
    std::filesystem::path destination_;
    std::unique_ptr<IDropTarget, ReleaseTarget> target_;
};
}

IDropTarget* CreateDropTarget(HWND owner, std::shared_ptr<const std::filesystem::path> folder) {
    return new (std::nothrow) FolderDropTarget(owner, std::move(folder));
}
}
