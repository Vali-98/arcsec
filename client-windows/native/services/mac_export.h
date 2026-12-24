#pragma once
#include "files.h"
#include "platform/process.h"
#include <atomic>
#include <condition_variable>
#include <thread>

namespace arcsec
{
class MacExport
{
  public:
    struct Events
    {
        Files::Progress progress;
        std::function<void(bool)> finished;
        std::function<void(std::wstring)> error;
        std::function<void(const Json &)> command;
        std::function<void()> ended;
    };
    MacExport(HWND video, std::wstring offer, Events events);
    MacExport(HWND video, std::vector<FileEntry> entries, Events events);
    ~MacExport();
    bool dragging() const
    {
        return !dropped.load() && !complete.load();
    }
    bool done() const
    {
        return complete.load();
    }

  private:
    void run(std::wstring, std::vector<FileEntry>, std::stop_token);
    void line(std::string);
    void release();
    void report();
    HWND video;
    Events events;
    Process process;
    std::vector<std::wstring> tokens;
    std::jthread worker, boundary;
    uint64_t inputLease = 0;
    std::atomic<bool> handedOff = false;
    std::atomic<bool> prepared = false, ready = false, dropped = false, copied = false, released = false,
                      reported = false, failed = false, complete = false;
};
} // namespace arcsec
