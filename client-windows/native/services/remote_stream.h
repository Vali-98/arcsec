#pragma once
#include "drag_cache.h"
#include <objidl.h>

namespace arcsec
{
class RemoteStream final : public IStream
{
  public:
    RemoteStream(std::shared_ptr<DragCache> cache, size_t index, uint64_t position = 0);
    ~RemoteStream();
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE Read(void *, ULONG, ULONG *) override;
    HRESULT STDMETHODCALLTYPE Write(const void *, ULONG, ULONG *) override
    {
        return STG_E_ACCESSDENIED;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) override;
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override
    {
        return STG_E_ACCESSDENIED;
    }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override;
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Revert() override
    {
        return STG_E_INVALIDFUNCTION;
    }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override
    {
        return STG_E_INVALIDFUNCTION;
    }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override
    {
        return STG_E_INVALIDFUNCTION;
    }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG *, DWORD) override;
    HRESULT STDMETHODCALLTYPE Clone(IStream **) override;

  private:
    HRESULT open();
    LONG references = 1;
    std::shared_ptr<DragCache> cache;
    size_t index;
    uint64_t position = 0;
    HANDLE file = INVALID_HANDLE_VALUE;
};
} // namespace arcsec
