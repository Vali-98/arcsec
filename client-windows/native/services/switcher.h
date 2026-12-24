#pragma once
#include "platform/json.h"
#include "ui/switcher_view.h"
#include "window_catalog.h"
#include <array>
#include <set>
#include <thread>

namespace arcsec
{
class UnifiedSwitcher
{
  public:
    struct Events
    {
        std::function<void(bool)> routing, inputSuspended;
        std::function<void(unsigned)> activateMac;
        std::function<void(std::wstring)> error;
    };
    explicit UnifiedSwitcher(Events events);
    ~UnifiedSwitcher();
    void enabled(bool value);
    void listMode(bool value)
    {
        alphabetical = value;
    }
    void macFocused(unsigned id);

  private:
    struct Result
    {
        enum Kind
        {
            catalog,
            preview,
            closed,
            failed
        } kind;
        Json value;
        unsigned id = 0;
        uint64_t generation = 0;
    };
    static UnifiedSwitcher *instance;
    static LRESULT CALLBACK keyboard(int, WPARAM, LPARAM);
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    static void CALLBACK foreground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    LRESULT message(UINT, WPARAM, LPARAM);
    void post(Result result);
    void cycle(int direction);
    void finish();
    void dismiss();
    void commit(size_t);
    void close(size_t);
    void observe();
    void recent(const std::string &key);
    std::string current() const;
    void previews();
    void updateCatalog(const Json &, uint64_t revision);
    Events events;
    HWND window = nullptr;
    HHOOK hook = nullptr;
    HWINEVENTHOOK observer = nullptr;
    SwitcherView view;
    std::jthread remoteWorker, previewWorker, actionWorker;
    std::vector<SwitchWindow> remote, entries;
    std::vector<std::string> history;
    std::array<bool, 256> held{};
    std::set<unsigned> swallowed;
    size_t selected = 0;
    unsigned currentMac = 0;
    bool running = false, active = false, pending = false, alphabetical = false;
    uint64_t generation = 0;
    std::atomic<uint64_t> focusRevision = 0;
};
} // namespace arcsec
