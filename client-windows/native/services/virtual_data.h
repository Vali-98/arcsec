#pragma once
#include "drag_cache.h"
#include <map>
#include <oleidl.h>

namespace arcsec
{
class VirtualData final : public IDataObject
{
  public:
    explicit VirtualData(std::shared_ptr<DragCache> cache);
    ~VirtualData();
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *, STGMEDIUM *) override;
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *) override;
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *output) override
    {
        if (output)
            output->ptd = nullptr;
        return DATA_S_SAMEFORMATETC;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override;
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD, IEnumFORMATETC **) override;
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

  private:
    struct Stored
    {
        FORMATETC format;
        STGMEDIUM medium;
    };
    LONG references = 1;
    std::shared_ptr<DragCache> cache;
    CLIPFORMAT descriptor, contents, origin, effect;
    std::map<CLIPFORMAT, Stored> shell;
};
} // namespace arcsec
