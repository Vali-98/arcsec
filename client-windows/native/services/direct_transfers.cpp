#include "direct_transfers.h"
#include "platform/text.h"
#include "video/viewport.h"
#include "drag_input.h"
#include <cstring>
#include <roapi.h>

namespace arcsec
{
namespace
{
constexpr UINT readyMessage = WM_APP + 70;
}
DirectTransfers::DirectTransfers(HWND surface, Events callbacks)
    : video(surface), events(std::move(callbacks))
{
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecNativeDirectTransfers";
    type.lpfnWndProc = procedure;
    RegisterClassW(&type);
    window = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, type.hInstance,
                             this);
    if (!window)
        throw std::runtime_error("Cannot initialize direct file drops");
    copier = std::jthread([this](std::stop_token stop) {
        auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
        if (FAILED(initialized))
            return;
        while (!stop.stop_requested())
        {
            Copy request;
            {
                std::unique_lock lock(gate);
                available.wait(lock, stop, [&] { return !queue.empty(); });
                if (stop.stop_requested())
                    break;
                request = std::move(queue.front());
                queue.pop_front();
            }
            try
            {
                copy(request, stop);
            }
            catch (const std::exception &failure)
            {
                if (events.command)
                    events.command(
                        fileRequest(L"desktop-drop-cancel").set(L"token", Json::string(request.token)));
                if (events.finished)
                    events.finished(false);
                if (!stop.stop_requested() && events.error)
                    events.error(wide(failure.what()));
            }
        }
        RoUninitialize();
    });
}
DirectTransfers::~DirectTransfers()
{
    try
    {
        abort();
    }
    catch (...)
    {
    }
    copier.request_stop();
    available.notify_all();
    if (preparation.joinable())
        preparation.join();
    if (copier.joinable())
        copier.join();
    MSG message{};
    while (PeekMessageW(&message, window, readyMessage, readyMessage, PM_REMOVE))
        delete reinterpret_cast<Ready *>(message.lParam);
    DestroyWindow(window);
}
void DirectTransfers::move()
{
    if (nonce && IsWindow(video))
        PostMessageW(video, WM_APP + 20, x | (static_cast<uint64_t>(y) << 16),
                     phase | (static_cast<uint64_t>(nonce) << 16));
}
void DirectTransfers::abort()
{
    preparation.request_stop();
    if (nonce)
    {
        auto saved = phase;
        phase = 2;
        move();
        phase = saved;
    }
    if (!gesture.empty() && events.command)
        events.command(fileRequest(L"desktop-drag-abort").set(L"gesture", Json::string(gesture)));
    if (phase != 1)
    {
        std::lock_guard lock(gate);
        std::erase_if(sources, [&](const auto &item) {
            return item.second->gesture == gesture && !item.second->requested;
        });
    }
    nonce = 0;
    finishDragGuard(video, inputLease);
    inputLease = 0;
    gesture.clear();
    ++generation;
}
bool DirectTransfers::packet(std::span<const std::byte> bytes)
{
    if (bytes.size() < 16 || bytes.size() > 1024 * 1024 || bytes.size() % 2)
        return false;
    uint32_t header[4];
    std::memcpy(header, bytes.data(), 16);
    if (header[0] > 3 || header[3] > 256 || (header[0] && header[3]))
        return false;
    std::vector<std::wstring> paths;
    size_t offset = 16;
    for (unsigned i = 0; i < header[3]; ++i)
    {
        std::wstring path;
        bool ended = false;
        while (offset + 2 <= bytes.size())
        {
            wchar_t c;
            std::memcpy(&c, bytes.data() + offset, 2);
            offset += 2;
            if (!c)
            {
                ended = true;
                break;
            }
            path += c;
            if (path.size() > 32767)
                return false;
        }
        if (!ended || path.empty())
            return false;
        paths.push_back(std::move(path));
    }
    if (offset != bytes.size())
        return false;
    if (header[0] == 2)
    {
        abort();
        return true;
    }
    POINT point{static_cast<LONG>(header[1]), static_cast<LONG>(header[2])};
    ScreenToClient(video, &point);
    RECT area{};
    GetClientRect(video, &area);
    auto width = static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(GetPropW(video, L"ArcsecWidth"))),
         height = static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(GetPropW(video, L"ArcsecHeight")));
    if (!width || !height)
        return false;
    auto viewport = videoViewport(area.right, area.bottom, width, height);
    if (viewport.right - viewport.left < 2 || viewport.bottom - viewport.top < 2)
        return false;
    x = static_cast<unsigned>(std::clamp<int64_t>(
        int64_t(point.x - viewport.left) * 65535 / (viewport.right - viewport.left - 1), 0, 65535));
    y = static_cast<unsigned>(std::clamp<int64_t>(
        int64_t(point.y - viewport.top) * 65535 / (viewport.bottom - viewport.top - 1), 0, 65535));
    if (header[0] == 0)
    {
        if (paths.empty())
            return false;
        begin(std::move(paths));
    }
    else
    {
        phase = header[0] == 3 ? 1 : 0;
        move();
        if (phase == 1 && nonce)
        {
            finishDragGuard(video, inputLease);
            inputLease = 0;
        }
    }
    return true;
}
void DirectTransfers::begin(std::vector<std::wstring> paths)
{
    abort();
    if (preparation.joinable())
        preparation.join();
    gesture = uniqueId();
    log(L"File drag: preparing native Mac source");
    inputLease = newDragLease();
    PostMessageW(video, Messages::dragGuard, 3, static_cast<LPARAM>(inputLease));
    phase = 0;
    auto id = gesture;
    auto version = generation;
    auto startX = x, startY = y;
    preparation = std::jthread([this, paths = std::move(paths), id, version, startX,
                                startY](std::stop_token stop) {
        auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
        Ready result{version, 0, {}};
        try
        {
            check(initialized, "Cannot initialize file drag");
            auto manifest = localManifest(paths, stop);
            auto batch = std::make_shared<Batch>();
            for (const auto &item : manifest)
                batch->total += item.size;
            auto items = Json::array();
            std::map<std::wstring, std::shared_ptr<Root>> roots;
            for (const auto &item : manifest)
            {
                if (item.relative.find(L'/') != std::wstring::npos)
                    continue;
                auto root = std::make_shared<Root>();
                root->gesture = id;
                root->name = item.relative;
                root->batch = batch;
                root->created = GetTickCount64();
                for (const auto &child : manifest)
                    if (child.relative == item.relative || child.relative.starts_with(item.relative + L"/"))
                        root->items.push_back(child);
                auto token = uniqueId();
                roots[token] = root;
                items.append(Json::object()
                                 .set(L"id", Json::string(token))
                                 .set(L"name", Json::string(root->name))
                                 .set(L"directory", Json::boolean(item.directory)));
                ++batch->count;
            }
            {
                std::lock_guard lock(gate);
                std::erase_if(sources, [](const auto &item) {
                    return GetTickCount64() - item.second->created > 30 * 60 * 1000;
                });
                if (sources.size() + roots.size() > 1024)
                    throw std::runtime_error("Too many pending dragged items");
                sources.insert(roots.begin(), roots.end());
            }
            auto reply = Files::command(fileRequest(L"desktop-drag-begin")
                                            .set(L"gesture", Json::string(id))
                                            .set(L"items", items)
                                            .set(L"x", Json::number(startX))
                                            .set(L"y", Json::number(startY)),
                                        stop);
            auto nonce = reply.at(L"nonce").number();
            if (nonce < 1 || nonce > UINT_MAX)
                throw std::runtime_error("Invalid file drag response");
            result.nonce = static_cast<unsigned>(nonce);
        }
        catch (const std::exception &failure)
        {
            if (!stop.stop_requested())
                result.error = wide(failure.what());
        }
        if (SUCCEEDED(initialized))
            RoUninitialize();
        if (!stop.stop_requested())
        {
            auto ready = new Ready(std::move(result));
            if (!PostMessageW(window, readyMessage, 0, reinterpret_cast<LPARAM>(ready)))
                delete ready;
        }
    });
}
void DirectTransfers::supply(const Json &request)
{
    auto id = request.at(L"id").text(), token = request.at(L"token").text();
    if (!validCapability(token))
        return;
    {
        std::lock_guard lock(gate);
        auto found = sources.find(id);
        if (found == sources.end() || found->second->requested)
            return;
        found->second->requested = true;
        queue.push_back({id, token, found->second});
    }
    available.notify_one();
}
void DirectTransfers::copy(const Copy &request, std::stop_token stop)
{
    auto &batch = *request.root->batch;
    for (const auto &item : request.root->items)
    {
        auto suffix = item.relative.size() == request.root->name.size()
                          ? L""
                          : item.relative.substr(request.root->name.size() + 1);
        auto destination = request.token + (suffix.empty() ? L"" : L"/" + suffix);
        if (item.directory)
        {
            if (!suffix.empty())
                Files::createFolder(destination, stop, L"drop-mkdir");
            continue;
        }
        if (std::filesystem::file_size(item.source) != item.size)
            throw std::runtime_error("A file changed during drag preparation");
        Files::upload(
            destination, item.source, stop,
            [&](uint64_t copied, uint64_t) {
                if (events.progress)
                    events.progress(batch.copied + copied, batch.total);
            },
            L"drop-upload");
        batch.copied += item.size;
    }
    Files::command(fileRequest(L"desktop-drop-complete").set(L"token", Json::string(request.token)), stop);
    {
        std::lock_guard lock(gate);
        sources.erase(request.id);
    }
    if (++batch.completed == batch.count && events.finished)
        events.finished(true);
}
LRESULT CALLBACK DirectTransfers::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<DirectTransfers *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<DirectTransfers *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        self->window = handle;
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self && message == readyMessage)
    {
        std::unique_ptr<Ready> value(reinterpret_cast<Ready *>(l));
        if (value->generation == self->generation)
        {
            if (!value->error.empty())
            {
                if (self->events.error)
                    self->events.error(value->error);
            }
            else
            {
                self->nonce = value->nonce;
                self->move();
                log(L"File drag: native Mac source ready");
                if (self->phase == 1)
                {
                    finishDragGuard(self->video, self->inputLease);
                    self->inputLease = 0;
                }
            }
        }
        return 0;
    }
    return DefWindowProcW(handle, message, w, l);
}
} // namespace arcsec
