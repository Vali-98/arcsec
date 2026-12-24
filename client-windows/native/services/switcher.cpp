#include "switcher.h"
#include "files.h"
#include "platform/text.h"
#include <algorithm>
#include <condition_variable>
#include <roapi.h>

namespace arcsec
{
namespace
{
constexpr UINT cycleMessage = WM_APP + 60, finishMessage = WM_APP + 61, dismissMessage = WM_APP + 62,
               resultMessage = WM_APP + 63, focusMessage = WM_APP + 64;
}
UnifiedSwitcher *UnifiedSwitcher::instance = nullptr;
UnifiedSwitcher::UnifiedSwitcher(Events callbacks) : events(std::move(callbacks))
{
    instance = this;
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecNativeSwitcherService";
    type.lpfnWndProc = procedure;
    RegisterClassW(&type);
    window = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, type.hInstance,
                             this);
    if (!window)
        throw std::runtime_error("Cannot initialize window switcher");
    view.selected = [this](size_t index) { commit(index); };
    view.closeRequested = [this](size_t index) { close(index); };
}
UnifiedSwitcher::~UnifiedSwitcher()
{
    enabled(false);
    instance = nullptr;
    DestroyWindow(window);
}
void UnifiedSwitcher::enabled(bool value)
{
    if (running == value)
        return;
    running = value;
    if (value)
    {
        held.fill(false);
        for (auto key :
             {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN})
            held[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
        observer = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, foreground, 0,
                                   0, WINEVENT_OUTOFCONTEXT);
        remoteWorker = std::jthread([this](std::stop_token stop) {
            auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
            if (FAILED(initialized))
            {
                post({Result::failed, Json{}, 0, 0});
                return;
            }
            std::mutex gate;
            std::unique_lock lock(gate);
            std::condition_variable_any wake;
            while (!stop.stop_requested())
            {
                try
                {
                    auto revision = focusRevision.load();
                    auto response = Files::command(fileRequest(L"desktop-list"), stop);
                    if (!stop.stop_requested())
                        post({Result::catalog, std::move(response), 0, revision});
                }
                catch (...)
                { /* Retry while the paired session remains active. */
                }
                wake.wait_for(lock, stop, std::chrono::seconds(3), [] { return false; });
            }
            RoUninitialize();
        });
    }
    else
    {
        if (hook)
        {
            UnhookWindowsHookEx(hook);
            hook = nullptr;
        }
        if (observer)
        {
            UnhookWinEvent(observer);
            observer = nullptr;
        }
        if (events.routing)
            events.routing(false);
        remoteWorker.request_stop();
        previewWorker.request_stop();
        actionWorker.request_stop();
        if (remoteWorker.joinable())
            remoteWorker.join();
        if (previewWorker.joinable())
            previewWorker.join();
        if (actionWorker.joinable())
            actionWorker.join();
        dismiss();
        remote.clear();
        history.clear();
        currentMac = 0;
        swallowed.clear();
        held.fill(false);
        MSG message{};
        while (PeekMessageW(&message, window, resultMessage, resultMessage, PM_REMOVE))
            delete reinterpret_cast<Result *>(message.lParam);
    }
}
void UnifiedSwitcher::post(Result value)
{
    auto result = new Result(std::move(value));
    if (!PostMessageW(window, resultMessage, 0, reinterpret_cast<LPARAM>(result)))
        delete result;
}
void CALLBACK UnifiedSwitcher::foreground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
{
    if (instance)
        PostMessageW(instance->window, focusMessage, 0, 0);
}
std::string UnifiedSwitcher::current() const
{
    auto focused = GetForegroundWindow();
    if (!focused)
        return {};
    return ownWindow(focused) ? (currentMac ? "m:" + std::to_string(currentMac) : "")
                              : "w:" + std::to_string(reinterpret_cast<uintptr_t>(focused));
}
void UnifiedSwitcher::recent(const std::string &key)
{
    if (key.empty())
        return;
    std::erase(history, key);
    history.insert(history.begin(), key);
    if (history.size() > 512)
        history.resize(512);
}
void UnifiedSwitcher::observe()
{
    if (running && !active && !pending)
        recent(current());
}
void UnifiedSwitcher::macFocused(unsigned id)
{
    ++focusRevision;
    if (!running)
        return;
    currentMac = id;
    observe();
}
LRESULT CALLBACK UnifiedSwitcher::keyboard(int code, WPARAM message, LPARAM data)
{
    auto self = instance;
    if (code < 0 || !self || !self->hook)
        return CallNextHookEx(nullptr, code, message, data);
    const auto &event = *reinterpret_cast<KBDLLHOOKSTRUCT *>(data);
    if (event.dwExtraInfo == 0x415243534B5550)
        return CallNextHookEx(nullptr, code, message, data);
    bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    unsigned key = event.vkCode;
    if (key == VK_SHIFT)
        key = event.scanCode == 0x36 ? VK_RSHIFT : VK_LSHIFT;
    if (key == VK_CONTROL)
        key = event.flags & LLKHF_EXTENDED ? VK_RCONTROL : VK_LCONTROL;
    if (key == VK_MENU)
        key = event.flags & LLKHF_EXTENDED ? VK_RMENU : VK_LMENU;
    if (key < self->held.size())
        self->held[key] = down;
    if (!down && self->swallowed.erase(event.vkCode))
        return 1;
    auto held = [&](int left, int right) {
        return self->held[left] || self->held[right] || (GetAsyncKeyState(left) & 0x8000) ||
               (GetAsyncKeyState(right) & 0x8000);
    };
    bool alt = held(VK_LMENU, VK_RMENU) || (event.flags & LLKHF_ALTDOWN);
    if (down && event.vkCode == VK_TAB && alt && !held(VK_LCONTROL, VK_RCONTROL) && !held(VK_LWIN, VK_RWIN))
    {
        self->swallowed.insert(VK_TAB);
        self->pending = true;
        PostMessageW(self->window, cycleMessage, held(VK_LSHIFT, VK_RSHIFT) ? -1 : 1, 0);
        return 1;
    }
    if (self->active || self->pending)
    {
        if (!down && (key == VK_LMENU || key == VK_RMENU))
            PostMessageW(self->window, finishMessage, 0, 0);
        else if (down && (key == VK_ESCAPE || key == VK_RETURN))
        {
            self->swallowed.insert(key);
            PostMessageW(self->window, key == VK_ESCAPE ? dismissMessage : finishMessage, 0, 0);
            return 1;
        }
        else if (down && (key == VK_LEFT || key == VK_UP || key == VK_RIGHT || key == VK_DOWN))
        {
            self->swallowed.insert(key);
            PostMessageW(self->window, cycleMessage, (key == VK_LEFT || key == VK_UP) ? -1 : 1, 0);
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}
void UnifiedSwitcher::cycle(int direction)
{
    if (!running)
        return;
    if (!active)
    {
        auto origin = current();
        recent(origin);
        entries = localWindows();
        entries.insert(entries.end(), remote.begin(), remote.end());
        if (entries.empty())
        {
            pending = false;
            return;
        }
        if (alphabetical)
            std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
                auto order = CompareStringOrdinal(a.app.c_str(), -1, b.app.c_str(), -1, TRUE);
                return order == CSTR_EQUAL ? CompareStringOrdinal(a.title.c_str(), -1, b.title.c_str(), -1,
                                                                  TRUE) == CSTR_LESS_THAN
                                           : order == CSTR_LESS_THAN;
            });
        else
            std::stable_sort(entries.begin(), entries.end(), [&](const auto &a, const auto &b) {
                return std::find(history.begin(), history.end(), a.key()) <
                       std::find(history.begin(), history.end(), b.key());
            });
        auto found = std::find_if(entries.begin(), entries.end(),
                                  [&](const auto &entry) { return entry.key() == origin; });
        int initial =
            found == entries.end() ? (direction > 0 ? -1 : 0) : static_cast<int>(found - entries.begin());
        selected = static_cast<size_t>((initial + direction + static_cast<int>(entries.size())) %
                                       static_cast<int>(entries.size()));
        active = true;
        pending = false;
        ++generation;
        if (events.inputSuspended)
            events.inputSuspended(true);
        previews();
    }
    else
        selected = (selected + entries.size() + direction) % entries.size();
    view.present(entries, selected, alphabetical);
}
void UnifiedSwitcher::previews()
{
    previewWorker.request_stop();
    if (previewWorker.joinable())
        previewWorker.join();
    if (alphabetical)
        return;
    auto snapshot = entries;
    auto gesture = generation;
    previewWorker = std::jthread([this, snapshot = std::move(snapshot), gesture](std::stop_token stop) {
        auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
        if (FAILED(initialized))
            return;
        for (const auto &entry : snapshot)
        {
            if (stop.stop_requested())
                break;
            if (!entry.remote)
                continue;
            try
            {
                auto response = Files::command(
                    fileRequest(L"desktop-preview").set(L"id", Json::number(entry.remote)), stop);
                if (!stop.stop_requested())
                    post({Result::preview, std::move(response), entry.remote, gesture});
            }
            catch (...)
            {
            }
        }
        RoUninitialize();
    });
}
void UnifiedSwitcher::finish()
{
    if (active && !entries.empty())
        commit(selected);
    else
        pending = false;
}
void UnifiedSwitcher::dismiss()
{
    bool wasActive = active;
    active = pending = false;
    ++generation;
    previewWorker.request_stop();
    view.dismiss();
    entries.clear();
    if (wasActive && events.inputSuspended)
        events.inputSuspended(false);
}
void UnifiedSwitcher::commit(size_t index)
{
    ++focusRevision;
    if (!active || index >= entries.size())
        return;
    auto entry = entries[index];
    dismiss();
    try
    {
        if (entry.remote)
        {
            currentMac = entry.remote;
            if (events.activateMac)
                events.activateMac(entry.remote);
        }
        else
            activateWindow(entry);
        recent(entry.key());
    }
    catch (const std::exception &failure)
    {
        if (events.error)
            events.error(wide(failure.what()));
    }
}
void UnifiedSwitcher::close(size_t index)
{
    if (!active || index >= entries.size())
        return;
    auto entry = entries[index];
    auto gesture = generation;
    if (!entry.remote)
    {
        try
        {
            closeWindow(entry);
        }
        catch (const std::exception &failure)
        {
            if (events.error)
                events.error(wide(failure.what()));
        }
        return;
    }
    actionWorker.request_stop();
    if (actionWorker.joinable())
        actionWorker.join();
    actionWorker = std::jthread([this, entry, gesture](std::stop_token stop) {
        auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
        if (FAILED(initialized))
            return;
        try
        {
            Files::command(fileRequest(L"desktop-close").set(L"id", Json::number(entry.remote)), stop);
            post({Result::closed, Json{}, entry.remote, gesture});
        }
        catch (...)
        {
            if (!stop.stop_requested())
                post({Result::failed, Json{}, 0, gesture});
        }
        RoUninitialize();
    });
}
void UnifiedSwitcher::updateCatalog(const Json &value, uint64_t revision)
{
    std::vector<SwitchWindow> refreshed;
    for (const auto &item : value.at(L"windows").items())
    {
        auto id = item.at(L"id").number();
        if (id < 1 || id > UINT_MAX)
            continue;
        refreshed.push_back(
            {nullptr, 0, static_cast<unsigned>(id), item.at(L"app").text(), item.at(L"title").text()});
        if (refreshed.size() == 160)
            break;
    }
    remote = std::move(refreshed);
    if (!hook && running)
    {
        hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, GetModuleHandleW(nullptr), 0);
        if (events.routing)
            events.routing(hook != nullptr);
        if (!hook && events.error)
            events.error(L"Cannot capture Alt+Tab");
    }
    if (!active && !pending && value.has(L"focused") && revision == focusRevision.load())
    {
        auto id = value.at(L"focused").number();
        if (id >= 0 && id <= UINT_MAX)
            currentMac = static_cast<unsigned>(id);
        observe();
    }
    if (active)
    {
        auto old = entries[selected].key();
        std::erase_if(entries, [&](const auto &entry) {
            return entry.remote
                       ? std::none_of(remote.begin(), remote.end(),
                                      [&](const auto &remote) { return remote.remote == entry.remote; })
                       : !IsWindow(entry.window);
        });
        if (entries.empty())
        {
            dismiss();
            return;
        }
        auto found = std::find_if(entries.begin(), entries.end(),
                                  [&](const auto &entry) { return entry.key() == old; });
        selected = found == entries.end() ? std::min(selected, entries.size() - 1)
                                          : static_cast<size_t>(found - entries.begin());
        view.present(entries, selected, alphabetical);
    }
}
LRESULT CALLBACK UnifiedSwitcher::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<UnifiedSwitcher *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<UnifiedSwitcher *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        self->window = handle;
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        try
        {
            return self->message(message, w, l);
        }
        catch (const std::exception &failure)
        {
            self->dismiss();
            if (self->events.error)
                self->events.error(wide(failure.what()));
            return 0;
        }
    return DefWindowProcW(handle, message, w, l);
}
LRESULT UnifiedSwitcher::message(UINT message, WPARAM w, LPARAM l)
{
    if (message == cycleMessage)
    {
        cycle(static_cast<int>(w));
        return 0;
    }
    if (message == finishMessage)
    {
        finish();
        return 0;
    }
    if (message == dismissMessage)
    {
        dismiss();
        return 0;
    }
    if (message == focusMessage)
    {
        observe();
        return 0;
    }
    if (message == resultMessage)
    {
        std::unique_ptr<Result> result(reinterpret_cast<Result *>(l));
        if (!running)
            return 0;
        if (result->kind == Result::catalog)
            updateCatalog(result->value, result->generation);
        else if (result->kind == Result::preview && active && result->generation == generation)
            view.preview(result->id, utf8(result->value.at(L"image").text()));
        else if (result->kind == Result::failed && events.error)
            events.error(L"Window operation failed");
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}
} // namespace arcsec
