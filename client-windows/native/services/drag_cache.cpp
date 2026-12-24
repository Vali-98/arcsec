#include "drag_cache.h"
#include "platform/text.h"
#include "transfer_manifest.h"
#include "ui/profile.h"
#include <roapi.h>
#include <set>

namespace arcsec
{
void pruneDragCaches()
{
    auto root = std::filesystem::absolute(settingsDirectory() / L"drag-cache").lexically_normal();
    std::error_code error;
    if (!std::filesystem::exists(root, error))
        return;
    for (const auto &entry : std::filesystem::directory_iterator(root, error))
    {
        auto path = std::filesystem::absolute(entry.path()).lexically_normal();
        if (path.parent_path() != root || !validCapability(path.filename().wstring()))
            continue;
        auto attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        auto modified = entry.last_write_time(error);
        if (error)
        {
            error.clear();
            continue;
        }
        if (std::filesystem::file_time_type::clock::now() - modified > std::chrono::hours(24))
            std::filesystem::remove_all(path, error);
        error.clear();
    }
}
DragCache::DragCache(std::vector<FileEntry> entries, Events callbacks, std::filesystem::path root)
    : files(std::move(entries)), events(std::move(callbacks))
{
    if (files.empty() || files.size() > 10000)
        throw std::runtime_error("Invalid drag manifest");
    folder = (root.empty() ? settingsDirectory() / L"drag-cache" : root) / uniqueId();
    std::filesystem::create_directories(folder);
    std::set<std::wstring> used;
    try
    {
        for (const auto &file : files)
        {
            auto name = transferName(file.name), lower = name;
            CharLowerBuffW(lower.data(), static_cast<DWORD>(lower.size()));
            if (!used.insert(lower).second)
                throw std::runtime_error("Folder names collide on Windows");
            safeNames.push_back(std::move(name));
            auto item = std::make_unique<Download>();
            item->event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!item->event)
                throw std::runtime_error("Cannot prepare file transfer");
            downloads.push_back(std::move(item));
            if (file.directory)
                std::filesystem::create_directories(path(safeNames.size() - 1));
            else
            {
                ++pending;
                total += file.size;
            }
        }
    }
    catch (...)
    {
        for (auto &item : downloads)
            CloseHandle(item->event);
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
        throw;
    }
    touch();
    if (!pending && events.ready)
        events.ready();
}
DragCache::~DragCache()
{
    stop();
    for (auto &item : downloads)
    {
        if (item->worker.joinable())
            item->worker.join();
        CloseHandle(item->event);
    }
    // CF_HDROP consumers may keep reading the cached paths after OLE returns.
    // Caches are private to Arcsec; stale successful caches are pruned at startup.
    if (!complete())
    {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }
}
void DragCache::progress(size_t index, uint64_t copied)
{
    touch();
    downloads[index]->copied = copied;
    std::lock_guard lock(progressGate);
    uint64_t sum = 0;
    for (auto &item : downloads)
        sum += item->copied.load();
    auto now = GetTickCount64();
    if (sum != total && now - lastReport < 80)
        return;
    lastReport = now;
    if (events.progress)
        events.progress(sum, total);
}
HRESULT DragCache::ensure(size_t index)
{
    touch();
    if (index >= files.size() || files[index].directory)
        return STG_E_INVALIDFUNCTION;
    if (!readAllowed())
        return E_PENDING;
    if (stopped())
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    auto &item = *downloads[index];
    {
        std::lock_guard lock(gate);
        if (!item.started)
        {
            item.started = true;
            item.worker = std::jthread([this, index] {
                auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
                auto &state = *downloads[index];
                try
                {
                    check(initialized, "Cannot initialize file transfer");
                    std::filesystem::create_directories(path(index).parent_path());
                    Files::download(
                        files[index].path, path(index), cancel.get_token(),
                        [this, index](uint64_t copied, uint64_t) { progress(index, copied); },
                        files[index].exported ? L"export-download" : L"download");
                    if (std::filesystem::file_size(path(index)) != files[index].size)
                        throw std::runtime_error("File changed during copying");
                    state.result = S_OK;
                    if (--pending == 0 && events.ready)
                        events.ready();
                }
                catch (const std::exception &failure)
                {
                    state.result = STG_E_READFAULT;
                    if (!stopped() && events.failed)
                        events.failed(wide(failure.what()));
                    stop();
                }
                touch();
                SetEvent(state.event);
                if (SUCCEEDED(initialized))
                    RoUninitialize();
            });
        }
    }
    while (WaitForSingleObject(item.event, 0) == WAIT_TIMEOUT)
    {
        if (stopped())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        DWORD completedIndex = 0;
        CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS | COWAIT_DISPATCH_WINDOW_MESSAGES, 50, 1, &item.event,
                                 &completedIndex);
    }
    touch();
    return item.result;
}
} // namespace arcsec
