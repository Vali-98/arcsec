#include "mac_export.h"
#include "platform/apartment.h"
#include "transfer_manifest.h"
#include "drag_input.h"
#include "input/drag_boundary.h"
#include <algorithm>

namespace arcsec
{
MacExport::MacExport(HWND surface, std::wstring offer, Events callbacks)
    : video(surface), events(std::move(callbacks))
{
    inputLease = newDragLease();
    if (!setDragGuard(video, 1, inputLease))
        throw std::runtime_error("Cannot protect the Mac file drag");
    boundary = std::jthread([this](std::stop_token stop) {
        std::mutex gate;
        std::unique_lock lock(gate);
        std::condition_variable_any wake;
        while (!stop.stop_requested() && !complete && !dropped)
        {
            POINT point{};
            RECT area{};
            GetCursorPos(&point);
            GetWindowRect(video, &area);
            auto hit = WindowFromPoint(point);
            bool bottomBuffer = point.x >= area.left && point.x < area.right && point.y >= area.bottom &&
                                point.y < area.bottom + dragBottomPadding(video);
            if (outsideDragBoundary(area, point, dragBottomPadding(video)) ||
                (!bottomBuffer && hit != video && !IsChild(video, hit)))
            {
                if (setDragGuard(video, 2, inputLease))
                    handedOff = true;
                break;
            }
            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0)
                break;
            wake.wait_for(lock, stop, std::chrono::milliseconds(8), [] { return false; });
        }
    });
    worker = std::jthread([this, offer = std::move(offer)](std::stop_token stop) { run(offer, {}, stop); });
}
MacExport::MacExport(HWND surface, std::vector<FileEntry> roots, Events callbacks)
    : video(surface), events(std::move(callbacks))
{
    worker = std::jthread([this, roots = std::move(roots)](std::stop_token stop) { run({}, roots, stop); });
}
MacExport::~MacExport()
{
    worker.request_stop();
    boundary.request_stop();
    if (worker.joinable())
        worker.join();
    if (boundary.joinable())
        boundary.join();
    finishDragGuard(video, inputLease);
}
void MacExport::release()
{
    if (released.exchange(true) || tokens.empty())
        return;
    try
    {
        auto values = Json::array();
        for (const auto &token : tokens)
            values.append(Json::string(token));
        if (events.command)
            events.command(fileRequest(L"desktop-export-release").set(L"tokens", values));
    }
    catch (...)
    {
    }
}
void MacExport::report()
{
    if (dropped && ready && !failed && !reported.exchange(true) && events.finished)
        events.finished(copied);
}
void MacExport::line(std::string text)
{
    try
    {
        auto value = Json::parse(text);
        auto kind = value.at(L"kind").text();
        if (kind == L"prepared")
        {
            prepared = true;
            log(L"File export: Windows source prepared");
        }
        else if (kind == L"ready")
        {
            ready = true;
            release();
            report();
        }
        else if (kind == L"dropped")
        {
            finishDragGuard(video, inputLease);
            copied = value.at(L"copied").boolean();
            dropped = true;
            if (events.ended)
                events.ended();
            report();
        }
        else if (kind == L"progress" && events.progress)
            events.progress(static_cast<uint64_t>(value.at(L"copied").number()),
                            static_cast<uint64_t>(value.at(L"total").number()));
        else if (kind == L"error")
        {
            failed = true;
            if (events.error)
                events.error(value.at(L"message").text());
        }
    }
    catch (...)
    {
        failed = true;
        if (events.error)
            events.error(L"Invalid drag worker response");
    }
}
void MacExport::run(std::wstring offer, std::vector<FileEntry> roots, std::stop_token stop)
{
    try
    {
        Apartment apartment;
        bool desktop = !offer.empty();
        if (desktop)
        {
            if (!validCapability(offer))
                throw std::runtime_error("Invalid dragged item offer");
            auto response =
                Files::command(fileRequest(L"desktop-export-offer").set(L"offer", Json::string(offer)), stop);
            for (const auto &item : response.at(L"entries").items())
            {
                auto path = item.at(L"path").text();
                if (!validCapability(path))
                    throw std::runtime_error("Invalid dragged item");
                tokens.push_back(path);
                auto size = item.at(L"size").number();
                if (size < 0 || size > 2ull * 1024 * 1024 * 1024)
                    throw std::runtime_error("Invalid dragged file size");
                roots.push_back({item.at(L"name").text(), path, item.at(L"directory").boolean(), true,
                                 static_cast<uint64_t>(size)});
            }
        }
        if (roots.empty() || roots.size() > 256)
            throw std::runtime_error("Choose fewer items to drag");
        auto manifest = expandExports(roots, stop);
        auto entries = Json::array();
        for (const auto &entry : manifest)
            entries.append(Json::object()
                               .set(L"name", Json::string(entry.name))
                               .set(L"path", Json::string(entry.path))
                               .set(L"directory", Json::boolean(entry.directory))
                               .set(L"exported", Json::boolean(entry.exported))
                               .set(L"size", Json::number(static_cast<double>(entry.size))));
        if (stop.stop_requested())
            throw std::runtime_error("Copy canceled");
        process.start({L"--drag-worker"}, [this](std::string message) { line(std::move(message)); });
        std::stop_callback cancel(stop, [this] { process.stop(); });
        process.write(Json::object().set(L"entries", entries).encode() + "\n");
        auto started = GetTickCount64();
        std::mutex gate;
        std::unique_lock lock(gate);
        std::condition_variable_any wake;
        while (!stop.stop_requested() && !failed && process.active())
        {
            if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) || (GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0)
                break;
            if (!prepared && GetTickCount64() - started > 10000)
                throw std::runtime_error("File drag preparation timed out");
            POINT point{};
            RECT area{};
            GetCursorPos(&point);
            GetWindowRect(video, &area);
            auto hit = WindowFromPoint(point);
            bool bottomBuffer = point.x >= area.left && point.x < area.right && point.y >= area.bottom &&
                                point.y < area.bottom + dragBottomPadding(video);
            bool inside = !outsideDragBoundary(area, point, dragBottomPadding(video)) &&
                          (bottomBuffer || hit == video || IsChild(video, hit));
            if (prepared && (!desktop || handedOff || !inside))
            {
                log(L"File export: handing off to Windows");
                DWORD_PTR ignored = 0;
                if (!SendMessageTimeoutW(video, WM_APP + 14, 1, 0, SMTO_ABORTIFHUNG, 250, &ignored))
                    throw std::runtime_error("Stream input stopped responding");
                process.write("BEGIN\n");
                process.closeInput();
                process.wait();
                break;
            }
            wake.wait_for(lock, stop, std::chrono::milliseconds(8), [] { return false; });
        }
        process.stop();
        release();
        if (!reported.exchange(true) && events.finished)
            events.finished(copied && ready && !failed);
        if (events.ended)
            events.ended();
    }
    catch (const std::exception &failure)
    {
        try
        {
            Apartment apartment;
            release();
        }
        catch (...)
        {
        }
        if (!stop.stop_requested() && events.error)
            events.error(wide(failure.what()));
        if (!reported.exchange(true) && events.finished)
            events.finished(false);
        if (events.ended)
            events.ended();
    }
    complete = true;
    boundary.request_stop();
    finishDragGuard(video, inputLease);
}
} // namespace arcsec
