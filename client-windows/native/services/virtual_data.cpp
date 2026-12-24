#include "virtual_data.h"
#include "remote_stream.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <shellapi.h>
#include <shlobj.h>
#include <span>

namespace arcsec
{
namespace
{
HRESULT memory(std::span<const std::byte> bytes, STGMEDIUM *result)
{
    auto handle = GlobalAlloc(GHND, bytes.size());
    if (!handle)
        return E_OUTOFMEMORY;
    auto target = GlobalLock(handle);
    if (!target)
    {
        GlobalFree(handle);
        return E_OUTOFMEMORY;
    }
    std::memcpy(target, bytes.data(), bytes.size());
    GlobalUnlock(handle);
    *result = {};
    result->tymed = TYMED_HGLOBAL;
    result->hGlobal = handle;
    return S_OK;
}
HRESULT duplicate(const STGMEDIUM &value, STGMEDIUM *result)
{
    if (value.tymed == TYMED_HGLOBAL)
    {
        auto size = GlobalSize(value.hGlobal);
        if (!size || size > 16 * 1024 * 1024)
            return DV_E_TYMED;
        auto source = GlobalLock(value.hGlobal);
        if (!source)
            return E_OUTOFMEMORY;
        auto status = memory({static_cast<std::byte *>(source), size}, result);
        GlobalUnlock(value.hGlobal);
        return status;
    }
    if (value.tymed == TYMED_ISTREAM)
    {
        STATSTG stat{};
        if (!value.pstm || FAILED(value.pstm->Stat(&stat, STATFLAG_NONAME)) ||
            stat.cbSize.QuadPart > 16 * 1024 * 1024)
            return DV_E_TYMED;
        *result = {};
        auto status = value.pstm->Clone(&result->pstm);
        if (SUCCEEDED(status))
            result->tymed = TYMED_ISTREAM;
        return status;
    }
    return DV_E_TYMED;
}
} // namespace
VirtualData::VirtualData(std::shared_ptr<DragCache> source) : cache(std::move(source))
{
    descriptor = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
    contents = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILECONTENTS));
    origin = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"ArcsecDragOrigin"));
    effect = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT));
}
VirtualData::~VirtualData()
{
    for (auto &[id, value] : shell)
    {
        (void)id;
        ReleaseStgMedium(&value.medium);
    }
}
HRESULT VirtualData::QueryInterface(REFIID id, void **result)
{
    if (!result)
        return E_POINTER;
    *result = nullptr;
    if (id != IID_IUnknown && id != IID_IDataObject)
        return E_NOINTERFACE;
    *result = static_cast<IDataObject *>(this);
    AddRef();
    return S_OK;
}
ULONG VirtualData::AddRef()
{
    return InterlockedIncrement(&references);
}
ULONG VirtualData::Release()
{
    auto result = InterlockedDecrement(&references);
    if (!result)
        delete this;
    return result;
}
HRESULT VirtualData::QueryGetData(FORMATETC *format)
{
    if (!format)
        return E_POINTER;
    if (format->dwAspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    auto found = shell.find(format->cfFormat);
    if (found != shell.end() && (format->tymed & found->second.medium.tymed))
        return S_OK;
    if ((format->cfFormat == descriptor || format->cfFormat == effect || format->cfFormat == origin ||
         format->cfFormat == CF_HDROP) &&
        (format->tymed & TYMED_HGLOBAL))
        return S_OK;
    if (format->cfFormat == contents && (format->tymed & TYMED_ISTREAM) && format->lindex >= -1 &&
        format->lindex < static_cast<LONG>(cache->entries().size()) &&
        (format->lindex == -1 || !cache->entries()[format->lindex].directory))
        return S_OK;
    return DV_E_FORMATETC;
}
HRESULT VirtualData::GetData(FORMATETC *format, STGMEDIUM *result)
{
    if (!result)
        return E_POINTER;
    *result = {};
    auto status = QueryGetData(format);
    if (FAILED(status))
        return status;
    cache->touch();
    try
    {
        auto found = shell.find(format->cfFormat);
        if (found != shell.end())
            return duplicate(found->second.medium, result);
        if (format->cfFormat == contents)
        {
            if (format->lindex < 0)
                return DV_E_LINDEX;
            result->tymed = TYMED_ISTREAM;
            result->pstm = new RemoteStream(cache, static_cast<size_t>(format->lindex));
            return S_OK;
        }
        if (format->cfFormat == effect || format->cfFormat == origin)
        {
            DWORD copy = DROPEFFECT_COPY;
            return memory(std::as_bytes(std::span(&copy, 1)), result);
        }
        if (format->cfFormat == descriptor)
        {
            size_t size =
                offsetof(FILEGROUPDESCRIPTORW, fgd) + cache->entries().size() * sizeof(FILEDESCRIPTORW);
            std::vector<std::byte> bytes(size);
            auto group = reinterpret_cast<FILEGROUPDESCRIPTORW *>(bytes.data());
            group->cItems = static_cast<UINT>(cache->entries().size());
            for (size_t i = 0; i < cache->entries().size(); ++i)
            {
                const auto &entry = cache->entries()[i];
                auto &row = group->fgd[i];
                row.dwFlags =
                    FD_UNICODE | FD_ATTRIBUTES | FD_PROGRESSUI | (entry.directory ? 0 : FD_FILESIZE);
                row.dwFileAttributes = entry.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
                row.nFileSizeHigh = static_cast<DWORD>(entry.size >> 32);
                row.nFileSizeLow = static_cast<DWORD>(entry.size);
                wcscpy_s(row.cFileName, cache->names()[i].c_str());
            }
            return memory(bytes, result);
        }
        if (format->cfFormat == CF_HDROP)
        {
            if (!cache->readAllowed())
                return DV_E_FORMATETC;
            std::set<std::wstring> roots;
            for (size_t i = 0; i < cache->entries().size(); ++i)
                if (!cache->entries()[i].directory)
                {
                    status = cache->ensure(i);
                    if (FAILED(status))
                        return status;
                }
            for (size_t i = 0; i < cache->names().size(); ++i)
            {
                auto name = cache->names()[i];
                auto count = static_cast<size_t>(std::count(name.begin(), name.end(), L'\\'));
                auto path = cache->path(i);
                while (count--)
                    path = path.parent_path();
                roots.insert(path.wstring());
            }
            std::wstring paths;
            for (const auto &root : roots)
            {
                paths += root;
                paths += L'\0';
            }
            paths += L'\0';
            std::vector<std::byte> bytes(sizeof(DROPFILES) + paths.size() * sizeof(wchar_t));
            auto header = reinterpret_cast<DROPFILES *>(bytes.data());
            header->pFiles = sizeof(DROPFILES);
            header->fWide = TRUE;
            std::memcpy(bytes.data() + sizeof(DROPFILES), paths.data(), paths.size() * sizeof(wchar_t));
            return memory(bytes, result);
        }
    }
    catch (...)
    {
        return E_FAIL;
    }
    return DV_E_FORMATETC;
}
HRESULT VirtualData::SetData(FORMATETC *format, STGMEDIUM *medium, BOOL release)
{
    if (!format || !medium)
        return E_POINTER;
    if (format->dwAspect != DVASPECT_CONTENT || format->ptd)
        return DV_E_FORMATETC;
    if (format->cfFormat == descriptor || format->cfFormat == contents || format->cfFormat == origin ||
        format->cfFormat == effect || format->cfFormat == CF_HDROP)
        return STG_E_ACCESSDENIED;
    if (shell.size() >= 64 && !shell.contains(format->cfFormat))
        return E_OUTOFMEMORY;
    STGMEDIUM copy{};
    auto status = duplicate(*medium, &copy);
    if (FAILED(status))
        return status;
    auto found = shell.find(format->cfFormat);
    if (found != shell.end())
        ReleaseStgMedium(&found->second.medium);
    shell[format->cfFormat] = {*format, copy};
    if (release)
        ReleaseStgMedium(medium);
    return S_OK;
}
HRESULT VirtualData::EnumFormatEtc(DWORD direction, IEnumFORMATETC **result)
{
    if (direction != DATADIR_GET)
        return E_NOTIMPL;
    std::vector<FORMATETC> formats{{descriptor, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
                                   {contents, nullptr, DVASPECT_CONTENT, -1, TYMED_ISTREAM},
                                   {origin, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
                                   {effect, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}};
    for (const auto &[id, value] : shell)
    {
        (void)id;
        formats.push_back(value.format);
    }
    return SHCreateStdEnumFmtEtc(static_cast<UINT>(formats.size()), formats.data(), result);
}
} // namespace arcsec
