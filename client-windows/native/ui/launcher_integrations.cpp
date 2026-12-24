#include "launcher.h"
#include "platform/text.h"

namespace arcsec
{
void Launcher::initializeIntegrations()
{
    auto failure = [this](std::wstring message) { post({Event::integrationFailed, utf8(message)}); };
    desktop = std::make_unique<Desktop>(failure);
    updateDirectDrops();
    switcher = std::make_unique<UnifiedSwitcher>(UnifiedSwitcher::Events{
        [this](bool enabled) {
            unifiedRouting = enabled;
            if (video)
            {
                if (enabled)
                    SetPropW(video, L"ArcsecUnifiedSwitcher", reinterpret_cast<HANDLE>(1));
                else
                    RemovePropW(video, L"ArcsecUnifiedSwitcher");
            }
            if (desktop)
                desktop->preferences(enabled, directTransfers != nullptr);
        },
        [this](bool suspended) { suspendInput(suspended || menu); },
        [this](unsigned id) {
            setMenu(false);
            if (streamView)
                streamView->focus();
            if (desktop)
                desktop->command(fileRequest(L"desktop-activate").set(L"id", Json::number(id)));
        },
        failure});
    switcher->listMode(settings.switcherList);
    switcher->enabled(settings.unifiedSwitcher);
    desktop->preferences(false, directTransfers != nullptr);
}
void Launcher::updateDirectDrops()
{
    if (!desktop || !streamView)
        return;
    if (settings.directDrops && !directTransfers)
        directTransfers = std::make_unique<DirectTransfers>(
            video,
            DirectTransfers::Events{[this, last = ULONGLONG{}](uint64_t copied, uint64_t total) mutable {
                                        auto now = GetTickCount64();
                                        if (copied && copied != total && now - last < 80)
                                            return;
                                        last = now;
                                        Event event{Event::integrationProgress, "Copying to Mac"};
                                        event.copied = copied;
                                        event.total = total;
                                        post(std::move(event));
                                    },
                                    [this](bool success) {
                                        post({Event::transferDone, {}, success ? 0u : 1u});
                                    },
                                    [this](std::wstring message) {
                                        post({Event::integrationFailed, utf8(message)});
                                    },
                                    [this](const Json &request) {
                                        if (desktop)
                                            desktop->command(request, false);
                                    }});
    else if (!settings.directDrops)
    {
        exports.clear();
        directTransfers.reset();
    }
    if (directTransfers)
        SetPropW(streamView->handle(), L"ArcsecDirectDrops", reinterpret_cast<HANDLE>(1));
    else
        RemovePropW(streamView->handle(), L"ArcsecDirectDrops");
    desktop->preferences(unifiedRouting, directTransfers != nullptr);
}
void Launcher::desktopEvent(std::string_view encoded)
{
    if (!connected || !desktop)
        return;
    try
    {
        auto event = Desktop::decodeEvent(encoded);
        auto kind = event.at(L"kind").text();
        if (kind == L"window-focus" && switcher)
        {
            auto id = event.at(L"id").number();
            if (id >= 0 && id <= UINT_MAX)
                switcher->macFocused(static_cast<unsigned>(id));
        }
        else if (kind == L"drop-request" && directTransfers)
            directTransfers->supply(event);
        else if (kind == L"drag-export")
            acceptMacExport(event);
        else if (kind == L"open-link")
        {
            auto id = event.at(L"id").text();
            if (id.size() > 64)
                return;
            bool opened = Desktop::openLink(event.at(L"url").text());
            desktop->command(fileRequest(L"desktop-link-ack")
                                 .set(L"id", Json::string(id))
                                 .set(L"opened", Json::boolean(opened)),
                             false);
        }
    }
    catch (...)
    {
        error(L"Desktop integration", L"Invalid host response.");
    }
}
void Launcher::acceptMacExport(const Json &event)
{
    if (!settings.directDrops || !desktop || !video)
        return;
    std::erase_if(exports, [](const auto &item) { return item->done(); });
    if (exports.size() >= 8 ||
        std::any_of(exports.begin(), exports.end(), [](const auto &item) { return item->dragging(); }))
        return;
    exports.push_back(std::make_unique<MacExport>(video, event.at(L"offer").text(), exportEvents()));
}
MacExport::Events Launcher::exportEvents()
{
    return MacExport::Events{[this](uint64_t copied, uint64_t total) {
                                 Event event{Event::integrationProgress, "Copying to Windows"};
                                 event.copied = copied;
                                 event.total = total;
                                 post(std::move(event));
                             },
                             [this](bool success) {
                                 post({Event::transferDone, {}, success ? 0u : 1u});
                             },
                             [this](std::wstring message) {
                                 post({Event::integrationFailed, utf8(message)});
                             },
                             [this](const Json &request) {
                                 if (desktop)
                                     desktop->command(request, false);
                             },
                             [this] { post({Event::exportEnded}); }};
}
} // namespace arcsec
