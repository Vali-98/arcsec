#include "drop_target.h"
#include "platform/text.h"
#include <ole2.h>
#include <shellapi.h>

namespace arcsec
{
namespace
{
class Target final : public IDropTarget
{
  public:
    LONG references = 1;
    std::function<bool(POINT)> accepts;
    std::function<void(std::vector<std::wstring>)> files;
    std::vector<std::wstring> paths;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override
    {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != IID_IDropTarget)
            return E_NOINTERFACE;
        *result = static_cast<IDropTarget *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return InterlockedIncrement(&references);
    }
    ULONG STDMETHODCALLTYPE Release() override
    {
        auto result = InterlockedDecrement(&references);
        if (!result)
            delete this;
        return result;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD, POINTL point, DWORD *effect) override
    {
        *effect = DROPEFFECT_NONE;
        paths.clear();
        FORMATETC origin{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"ArcsecDragOrigin")), nullptr,
                         DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        if (SUCCEEDED(data->QueryGetData(&origin)))
            return S_OK;
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        if (FAILED(data->GetData(&format, &medium)))
            return S_OK;
        try
        {
            auto drop = static_cast<HDROP>(medium.hGlobal);
            auto count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
            if (count && count <= 256)
                for (UINT index = 0; index < count; ++index)
                {
                    auto size = DragQueryFileW(drop, index, nullptr, 0);
                    if (!size || size > 32767)
                    {
                        paths.clear();
                        break;
                    }
                    std::wstring path(size + 1, L'\0');
                    DragQueryFileW(drop, index, path.data(), size + 1);
                    path.resize(size);
                    paths.push_back(std::move(path));
                }
            if (!paths.empty() && accepts({point.x, point.y}))
                *effect = DROPEFFECT_COPY;
        }
        catch (...)
        {
            paths.clear();
        }
        ReleaseStgMedium(&medium);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL point, DWORD *effect) override
    {
        *effect = !paths.empty() && accepts({point.x, point.y}) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        paths.clear();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *, DWORD, POINTL point, DWORD *effect) override
    {
        *effect = DROPEFFECT_NONE;
        try
        {
            if (!paths.empty() && accepts({point.x, point.y}))
            {
                files(std::move(paths));
                *effect = DROPEFFECT_COPY;
            }
        }
        catch (...)
        {
        }
        paths.clear();
        return S_OK;
    }
};
} // namespace
FolderDropTarget::FolderDropTarget(HWND handle, std::function<bool(POINT)> accepts,
                                   std::function<void(std::vector<std::wstring>)> files)
    : window(handle)
{
    check(OleInitialize(nullptr), "Cannot initialize folder drops");
    initialized = true;
    auto target = new Target();
    target->accepts = std::move(accepts);
    target->files = std::move(files);
    auto status = RegisterDragDrop(window, target);
    target->Release();
    if (FAILED(status))
    {
        OleUninitialize();
        initialized = false;
        check(status, "Cannot register folder drops");
    }
}
FolderDropTarget::~FolderDropTarget()
{
    if (initialized)
    {
        RevokeDragDrop(window);
        OleUninitialize();
    }
}
} // namespace arcsec
