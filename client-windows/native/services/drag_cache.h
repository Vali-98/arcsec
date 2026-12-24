#pragma once
#include "files.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <windows.h>

namespace arcsec
{
void pruneDragCaches();
class DragCache
{
  public:
    struct Events
    {
        Files::Progress progress;
        std::function<void()> ready;
        std::function<void(std::wstring)> failed;
    };
    DragCache(std::vector<FileEntry> entries, Events events, std::filesystem::path root = {});
    ~DragCache();
    HRESULT ensure(size_t index);
    bool readAllowed() const
    {
        return ended.load() || (GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0;
    }
    void touch()
    {
        activity = GetTickCount64();
    }
    void stop()
    {
        cancel.request_stop();
    }
    void finishedOle()
    {
        ended = true;
        touch();
    }
    bool stopped() const
    {
        return cancel.stop_requested();
    }
    bool complete() const
    {
        return pending.load() == 0;
    }
    ULONGLONG lastActivity() const
    {
        return activity.load();
    }
    const std::vector<FileEntry> &entries() const
    {
        return files;
    }
    const std::vector<std::wstring> &names() const
    {
        return safeNames;
    }
    std::filesystem::path path(size_t index) const
    {
        return folder / safeNames.at(index);
    }

  private:
    struct Download
    {
        HANDLE event = nullptr;
        std::jthread worker;
        std::atomic<uint64_t> copied = 0;
        HRESULT result = E_PENDING;
        bool started = false;
    };
    void progress(size_t, uint64_t);
    std::vector<FileEntry> files;
    std::vector<std::wstring> safeNames;
    std::vector<std::unique_ptr<Download>> downloads;
    std::filesystem::path folder;
    Events events;
    std::stop_source cancel;
    std::atomic<bool> ended = false;
    std::atomic<size_t> pending = 0;
    std::atomic<ULONGLONG> activity = 0;
    std::mutex gate, progressGate;
    ULONGLONG lastReport = 0;
    uint64_t total = 0;
};
} // namespace arcsec
