#include "remote_stream.h"
#include <algorithm>
#include <array>

namespace arcsec
{
RemoteStream::RemoteStream(std::shared_ptr<DragCache> source, size_t item, uint64_t offset)
    : cache(std::move(source)), index(item), position(offset)
{
}
RemoteStream::~RemoteStream()
{
    if (file != INVALID_HANDLE_VALUE)
        CloseHandle(file);
}
HRESULT RemoteStream::QueryInterface(REFIID id, void **result)
{
    if (!result)
        return E_POINTER;
    *result = nullptr;
    if (id != IID_IUnknown && id != IID_ISequentialStream && id != IID_IStream)
        return E_NOINTERFACE;
    *result = static_cast<IStream *>(this);
    AddRef();
    return S_OK;
}
ULONG RemoteStream::AddRef()
{
    return InterlockedIncrement(&references);
}
ULONG RemoteStream::Release()
{
    auto result = InterlockedDecrement(&references);
    if (!result)
        delete this;
    return result;
}
HRESULT RemoteStream::open()
{
    cache->touch();
    if (file != INVALID_HANDLE_VALUE)
        return S_OK;
    auto status = cache->ensure(index);
    if (FAILED(status))
        return status;
    file = CreateFileW(cache->path(index).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    return file == INVALID_HANDLE_VALUE ? HRESULT_FROM_WIN32(GetLastError()) : S_OK;
}
HRESULT RemoteStream::Read(void *buffer, ULONG count, ULONG *read)
{
    if (read)
        *read = 0;
    if (!buffer && count)
        return STG_E_INVALIDPOINTER;
    auto status = open();
    if (FAILED(status))
        return status;
    LARGE_INTEGER offset{};
    offset.QuadPart = position;
    if (!SetFilePointerEx(file, offset, nullptr, FILE_BEGIN))
        return STG_E_SEEKERROR;
    DWORD amount = 0;
    if (!ReadFile(file, buffer, count, &amount, nullptr))
        return STG_E_READFAULT;
    position += amount;
    if (read)
        *read = amount;
    cache->touch();
    return amount == count ? S_OK : S_FALSE;
}
HRESULT RemoteStream::Seek(LARGE_INTEGER offset, DWORD origin, ULARGE_INTEGER *result)
{
    cache->touch();
    int64_t base = origin == STREAM_SEEK_SET   ? 0
                   : origin == STREAM_SEEK_CUR ? static_cast<int64_t>(position)
                   : origin == STREAM_SEEK_END ? static_cast<int64_t>(cache->entries()[index].size)
                                               : -1;
    if (base < 0 || offset.QuadPart < -base || (offset.QuadPart > 0 && base > INT64_MAX - offset.QuadPart))
        return STG_E_INVALIDFUNCTION;
    position = static_cast<uint64_t>(base + offset.QuadPart);
    if (result)
        result->QuadPart = position;
    return S_OK;
}
HRESULT RemoteStream::Stat(STATSTG *result, DWORD)
{
    if (!result)
        return E_POINTER;
    *result = {};
    result->type = STGTY_STREAM;
    result->cbSize.QuadPart = cache->entries()[index].size;
    result->grfMode = STGM_READ;
    cache->touch();
    return S_OK;
}
HRESULT RemoteStream::Clone(IStream **result)
{
    if (!result)
        return E_POINTER;
    *result = new (std::nothrow) RemoteStream(cache, index, position);
    cache->touch();
    return *result ? S_OK : E_OUTOFMEMORY;
}
HRESULT RemoteStream::CopyTo(IStream *output, ULARGE_INTEGER count, ULARGE_INTEGER *read,
                             ULARGE_INTEGER *written)
{
    if (!output)
        return E_POINTER;
    uint64_t copied = 0, stored = 0;
    std::array<std::byte, 65536> bytes;
    while (copied < count.QuadPart)
    {
        ULONG amount = 0;
        auto status =
            Read(bytes.data(), static_cast<ULONG>(std::min<uint64_t>(bytes.size(), count.QuadPart - copied)),
                 &amount);
        if (FAILED(status))
            return status;
        if (!amount)
            break;
        ULONG size = 0;
        status = output->Write(bytes.data(), amount, &size);
        copied += amount;
        stored += size;
        if (FAILED(status))
            return status;
        if (size != amount)
            return STG_E_WRITEFAULT;
    }
    if (read)
        read->QuadPart = copied;
    if (written)
        written->QuadPart = stored;
    return S_OK;
}
} // namespace arcsec
