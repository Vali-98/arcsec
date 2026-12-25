#include "dark_choice.h"
#include "launcher.h"
#include "launcher_actions.h"
#include "platform/text.h"
#include "platform/monitor.h"
#include "session/frame_rate.h"
#include "panel_window.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

namespace arcsec
{
using namespace launcher_detail;
void Launcher::error(std::wstring title, std::wstring message)
{
    errorTitle = std::move(title);
    errorMessage = std::move(message);
    if (notifications)
        notifications->notice(errorTitle + L": " + errorMessage, true);
    InvalidateRect(window, nullptr, FALSE);
}
void Launcher::post(Event value)
{
    auto copy = new Event(std::move(value));
    if (closing || !PostMessageW(window, eventMessage, 0, reinterpret_cast<LPARAM>(copy)))
        delete copy;
}
void Launcher::probe()
{
    if (fixture || connecting || connected || probing || !validHost(settings.stream.host))
        return;
    probing = true;
    if (probeThread.joinable())
        probeThread.join();
    auto host = settings.stream.host;
    auto port = settings.stream.port;
    probeThread = std::thread([this, host, port] {
        try
        {
            auto result = runProcess({L"--probe", L"--address", host, L"--port", std::to_wstring(port)});
            bool valid = result.output.find("PAIRING_REQUIRED=") != std::string::npos;
            post({Event::probe, {}, valid ? 0u : 1u});
        }
        catch (...)
        {
            post({Event::probe, {}, 1});
        }
    });
}
void Launcher::connect()
{
    if (connecting || connected)
    {
        disconnect();
        return;
    }
    saveForm();
    errorMessage.clear();
    connecting = true;
    hideAfterDisconnect = false;
    disconnectRequested = false;
    performanceView.reset();
    available = false;
    if (connectionThread.joinable())
        connectionThread.join();
    try
    {
        pending = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 640, 400, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
        std::vector<std::wstring> args{L"--connect", L"--parent",
                                       std::to_wstring(reinterpret_cast<uintptr_t>(pending)),
                                       L"--cursor-mode",
                                       settings.stream.cursorMode == 0   ? L"host"
                                       : settings.stream.cursorMode == 2 ? L"scaled"
                                                                         : L"client"};
        unsigned vw = 0, vh = 0;
        MONITORINFOEXW monitor{};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        switch (settings.stream.resolution)
        {
        case 0:
            if (!EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode))
                throw std::runtime_error("Cannot read monitor resolution");
            vw = mode.dmPelsWidth & ~1u;
            vh = mode.dmPelsHeight & ~1u;
            break;
        case 2:
            vw = 1280;
            vh = 720;
            break;
        case 3:
            vw = 1920;
            vh = 1080;
            break;
        case 4:
            vw = 2560;
            vh = 1440;
            break;
        case 5:
            vw = 3840;
            vh = 2160;
            break;
        }
        args.insert(args.end(), {L"--width", std::to_wstring(vw), L"--height", std::to_wstring(vh)});
        args.insert(args.end(),{L"--fps",std::to_wstring(frameRateForMonitor(settings.stream.frameRate,monitorRefreshRate(window)))});
#ifdef ARCSEC_DEVELOPMENT_UI
        args.push_back(L"--performance");
#endif
        stream = std::make_unique<Process>();
        stream->start(args, [this](std::string line) { post({Event::line, std::move(line), 0}); });
        stream->closeInput();
        connectionThread = std::thread([this] {
            auto code = stream->wait();
            post({Event::exit, {}, code});
        });
        layout();
    }
    catch (...)
    {
        connecting = false;
        stream.reset();
        if (pending)
        {
            DestroyWindow(pending);
            pending = nullptr;
        }
        layout();
        throw;
    }
}
void Launcher::disconnect()
{
    disconnectRequested = true;
    if (stream)
        stream->stop(video);
}
void Launcher::suspendInput(bool suspended)
{
    if (video)
        PostMessageW(video, WM_APP + 14, suspended ? 1 : 0, 0);
}
void Launcher::focusVideo()
{
    if (streamView && !menu)
        streamView->focus();
}
void Launcher::setMenu(bool open)
{
    if (!streamView)
        return;
    menu = open;
    streamView->menuOpen(open);
    if (open)
    {
        streamView->positionMenu(window);
        ShowWindow(window, SW_SHOW);
        SetForegroundWindow(window);
        layout();
    }
    else
    {
        ShowWindow(window, SW_HIDE);
        streamView->focus();
    }
}
void Launcher::finishStream()
{
    exports.clear();
    directTransfers.reset();
    switcher.reset();
    desktop.reset();
    unifiedRouting = false;
    notifications.reset();
    latency.reset();
    if (streamView)
    {
        bool reopen = !hideAfterDisconnect && !closing;
        restorePanel(window, launcherStyle, launcherExStyle, launcherBounds, reopen);
        streamView.reset();
        if (reopen)
        {
            ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
        }
    }
    hideAfterDisconnect = false;
}
void Launcher::handleEvent(Event value)
{
    if (value.kind == Event::integrationFailed)
    {
        if (!connected || disconnectRequested || closing)
            return;
        error(L"Desktop integration", wide(value.text));
        return;
    }
    if (value.kind == Event::integrationProgress)
    {
        if (notifications && settings.transferToasts)
            notifications->transfer(wide(value.text), value.copied, value.total);
        return;
    }
    if (value.kind == Event::transferDone)
    {
        if (notifications && settings.transferToasts)
            notifications->finish(value.code == 0);
        return;
    }
    if (value.kind == Event::exportEnded)
    {
        suspendInput(menu);
        return;
    }
    if (value.kind == Event::paired || value.kind == Event::pairFailed)
    {
        pairingBusy = false;
        if (value.kind == Event::paired)
        {
            settings = Settings::load();
            pairing = false;
            pairPin.clear();
            errorMessage.clear();
            probe();
        }
        else
            error(L"Pairing failed", wide(value.text));
        layout();
        return;
    }
    if (value.kind == Event::probe)
    {
        available = value.code == 0;
        probing = false;
        if (probeAgain)
        {
            probeAgain = false;
            probe();
        }
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    if (value.kind == Event::exit)
    {
        pairThread.request_stop();
        if (pairThread.joinable())
            pairThread.join();
        pairingBusy = false;
        if (value.code && !closing && !pairing && !disconnectRequested && errorMessage.empty())
            error(L"Connection ended", L"Check that the Mac host is available.");
        connected = connecting = false;
        video = nullptr;
        menu = false;
        finishStream();
        if (pending)
        {
            DestroyWindow(pending);
            pending = nullptr;
        }
        layout();
        return;
    }
    auto &line = value.text;
    if (line.rfind("WINDOW_HANDLE=", 0) == 0)
        video = reinterpret_cast<HWND>(std::stoull(line.substr(14)));
    else if (line.rfind("Rendered ", 0) == 0 && connecting && !disconnectRequested)
    {
        connecting = false;
        connected = true;
        menu = false;
        GetWindowRect(window, &launcherBounds);
        launcherStyle = GetWindowLongPtrW(window, GWL_STYLE);
        launcherExStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
        streamView = std::make_unique<StreamView>(
            StreamView::Events{[this] { setMenu(!menu); }, [this] { disconnect(); },
                               [this] {
                                   auto [x, y] = streamView->position();
                                   settings.buttonX = x;
                                   settings.buttonY = y;
                                   settings.saveOptions();
                               },
                               [this](std::span<const std::byte> packet) {
                                   return directTransfers && directTransfers->packet(packet);
                               }});
        auto owner =
            streamView->create(video, settings.buttonX, settings.buttonY, settings.stream.fullscreen,
                               true, window);
        notifications = std::make_unique<Notifications>(owner);
        latency = std::make_unique<LatencyBadge>(owner, video);
        ShowWindow(window, SW_HIDE);
        SetWindowLongPtrW(window, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN);
        SetWindowLongPtrW(window, GWL_EXSTYLE, WS_EX_TOOLWINDOW);
        SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
        initializeIntegrations();
        layout();
        focusVideo();
    }
    else if (line.rfind("PAIRING_REQUIRED=", 0) == 0)
    {
        pairPin = wide(line.substr(17));
        pairing = true;
        errorMessage.clear();
        layout();
    }
    else if (line.rfind("ERROR:", 0) == 0)
        error(L"Connection failed", wide(line.substr(6)));
    else if (line.rfind("Keyboard immersive mode:", 0) == 0 && notifications)
        notifications->notice(line.find("ON") != std::string::npos ? L"Immersive keyboard on"
                                                                   : L"Immersive keyboard off");
    else if (line.rfind("DESKTOP_EVENT=", 0) == 0)
        desktopEvent(std::string_view(line).substr(14));
    if (line.rfind("DESKTOP_EVENT=", 0) != 0 && !line.empty())
        log(wide(line));
}
void Launcher::toggleFullscreen()
{
    if (streamView)
    {
        streamView->toggleFullscreen();
        return;
    }
    if (!fullscreen)
    {
        GetWindowRect(window, &saved);
        savedStyle = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info);
        SetWindowLongPtrW(window, GWL_STYLE, savedStyle & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(window, nullptr, info.rcMonitor.left, info.rcMonitor.top,
                     info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    else
    {
        SetWindowLongPtrW(window, GWL_STYLE, savedStyle);
        SetWindowPos(window, nullptr, saved.left, saved.top, saved.right - saved.left,
                     saved.bottom - saved.top, SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    fullscreen = !fullscreen;
    layout();
}

} // namespace arcsec
