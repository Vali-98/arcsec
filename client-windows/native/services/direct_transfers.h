#pragma once
#include "files.h"
#include "transfer_manifest.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <span>
#include <thread>
#include <windows.h>

namespace arcsec
{
class DirectTransfers
{
  public:
    struct Events
    {
        Files::Progress progress;
        std::function<void(bool)> finished;
        std::function<void(std::wstring)> error;
        std::function<void(const Json &)> command;
    };
    DirectTransfers(HWND video, Events events);
    ~DirectTransfers();
    bool packet(std::span<const std::byte> bytes);
    void supply(const Json &request);

  private:
    struct Batch
    {
        uint64_t total = 0, copied = 0;
        size_t count = 0, completed = 0;
    };
    struct Root
    {
        std::vector<LocalFile> items;
        std::wstring gesture, name;
        std::shared_ptr<Batch> batch;
        bool requested = false;
        ULONGLONG created = 0;
    };
    struct Copy
    {
        std::wstring id, token;
        std::shared_ptr<Root> root;
    };
    struct Ready
    {
        uint64_t generation;
        unsigned nonce;
        std::wstring error;
    };
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    void abort();
    void move();
    void begin(std::vector<std::wstring>);
    void copy(const Copy &, std::stop_token);
    HWND video = nullptr, window = nullptr;
    Events events;
    std::jthread preparation, copier;
    std::mutex gate;
    std::condition_variable_any available;
    std::map<std::wstring, std::shared_ptr<Root>> sources;
    std::deque<Copy> queue;
    std::wstring gesture;
    unsigned x = 0, y = 0, phase = 0, nonce = 0;
    uint64_t generation = 0;
    uint64_t inputLease = 0;
};
} // namespace arcsec
