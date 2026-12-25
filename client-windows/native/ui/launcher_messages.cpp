#include "dark_choice.h"
#include "launcher.h"
#include "launcher_actions.h"
#include "platform/text.h"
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
void Launcher::click(int id)
{
    if (id == connectionNav || id == settingsNav || id == developmentNav)
    {
        pageSettings = id == settingsNav;
#ifdef ARCSEC_DEVELOPMENT_UI
        pageDevelopment = id == developmentNav;
#endif
        scroll = 0;
        layout();
    }
    else if (id == expand && !connected)
    {
        advanced = !advanced;
        layout();
    }
    else if (id == refreshConnection)
    {
        saveForm();
        available = false;
        if (probing)
            probeAgain = true;
        else
            probe();
    }
    else if (id == connectAction)
        connect();
    else if (id == pairAction)
        pair();
    else if (id == dismissError)
    {
        errorMessage.clear();
        layout();
    }
    else if (id == menuHandle || id == closeMenu)
        setMenu(!menu);
    else if (id >= cursorHost && id <= cursorScaled)
    {
        settings.stream.cursorMode = id - cursorHost;
        settings.saveOptions();
        if (video)
            PostMessageW(video, WM_APP + 17, settings.stream.cursorMode, 0);
    }
    else if (id == backgroundOption)
    {
        settings.background = !settings.background;
        settings.saveOptions();
    }
    else if (id == swapOption)
    {
        settings.stream.swap = !settings.stream.swap;
        settings.save();
    }
    else if (id == fullscreenOption)
    {
        settings.stream.fullscreen = !settings.stream.fullscreen;
        settings.save();
    }
    else if (id == startupOption)
        setStartup(!startupEnabled());
    else if (id == unifiedOption)
    {
        settings.unifiedSwitcher = !settings.unifiedSwitcher;
        settings.saveOptions();
        if (switcher)
            switcher->enabled(settings.unifiedSwitcher);
    }
    else if (id == dropsOption)
    {
        settings.directDrops = !settings.directDrops;
        settings.saveOptions();
        updateDirectDrops();
    }
    else if (id == toastsOption)
    {
        settings.transferToasts = !settings.transferToasts;
        if (!settings.transferToasts && notifications)
            notifications->dismissTransfer();
        settings.saveOptions();
    }
    else if (id == layoutOption)
    {
        settings.switcherList = !settings.switcherList;
        settings.saveOptions();
        if (switcher)
            switcher->listMode(settings.switcherList);
    }
    else if (id == openLogs)
        ShellExecuteW(window, L"open", (settingsDirectory() / L"logs").c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
    else if (id >= 200)
        fileAction(id);
    InvalidateRect(window, nullptr, FALSE);
}
LRESULT Launcher::message(UINT message, WPARAM w, LPARAM l)
{
    if (drawChoice(message, w, l))
        return TRUE;
    if (tray.message(message, w, l))
        return message == WM_DRAWITEM || message == WM_MEASUREITEM ? TRUE : 0;
    if (message == WM_APP + 43 || (message == WM_COMMAND && LOWORD(w) == Tray::openCommand))
    {
        hideAfterDisconnect = false;
        if (streamView)
            setMenu(true);
        else
        {
            ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
        }
        return 0;
    }
    if (message == WM_COMMAND && LOWORD(w) == Tray::quitCommand)
    {
        exitRequested = true;
        SendMessageW(window, WM_CLOSE, 0, 0);
        return 0;
    }
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_PAINT)
    {
        paint();
        return 0;
    }
    if (message == WM_SIZE)
    {
        layout();
        return 0;
    }
    if (message == WM_DPICHANGED)
    {
        dpi = HIWORD(w);
        updateFieldFont();
        auto rect = reinterpret_cast<RECT *>(l);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
                     rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (target)
            target->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
        layout();
        return 0;
    }
    if (message == WM_GETMINMAXINFO && !connected)
    {
        auto info = reinterpret_cast<MINMAXINFO *>(l);
        info->ptMinTrackSize = {MulDiv(850, dpi, 96), MulDiv(640, dpi, 96)};
        return 0;
    }
    if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX || message == WM_CTLCOLORSTATIC)
    {
        auto context = reinterpret_cast<HDC>(w);
        SetTextColor(context, RGB(237, 241, 247));
        SetBkColor(context, RGB(18, 21, 25));
        static HBRUSH brush = CreateSolidBrush(RGB(18, 21, 25));
        return reinterpret_cast<LRESULT>(brush);
    }
    if (message == WM_COMMAND)
    {
        if (HIWORD(w) == EN_KILLFOCUS || HIWORD(w) == CBN_SELCHANGE)
            try
            {
                saveForm();
                probe();
            }
            catch (...)
            {
            }
        return 0;
    }
    if (message == WM_MOUSEMOVE && pressedFile >= 0 && (w & MK_LBUTTON))
    {
        if (std::abs(GET_X_LPARAM(l) - filePress.x) > GetSystemMetrics(SM_CXDRAG) ||
            std::abs(GET_Y_LPARAM(l) - filePress.y) > GetSystemMetrics(SM_CYDRAG))
        {
            auto index = pressedFile;
            pressedFile = -1;
            draggedFile = true;
            ReleaseCapture();
            dragSharedFile(static_cast<size_t>(index));
        }
        return 0;
    }
    if (message == WM_MOUSEMOVE)
    {
        float x = GET_X_LPARAM(l) * 96.f / dpi, y = GET_Y_LPARAM(l) * 96.f / dpi;
        if (handleDragging)
        {
            handleX = std::clamp(
                startX + (GET_X_LPARAM(l) - handlePress.x) / (std::max(1.f, width - 44) * dpi / 96), 0., 1.);
            handleY = std::clamp(
                startY + (GET_Y_LPARAM(l) - handlePress.y) / (std::max(1.f, height - 44) * dpi / 96), 0., 1.);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        int next = 0;
        for (const auto &hit : hits)
            if (hit.rect.contains(x, y))
                next = hit.id;
        if (next != hovered)
        {
            hovered = next;
            InvalidateRect(window, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
        TrackMouseEvent(&tracking);
        return 0;
    }
    if (message == WM_MOUSELEAVE)
    {
        hovered = 0;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_LBUTTONDOWN && hovered == menuHandle)
    {
        handleDragging = true;
        handlePress = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        startX = handleX;
        startY = handleY;
        SetCapture(window);
        return 0;
    }
    if (message == WM_LBUTTONDOWN)
    {
        draggedFile = false;
        if (hovered >= 1000 && hovered < 11000)
        {
            pressedFile = hovered - 1000;
            filePress = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            SetCapture(window);
        }
        return 0;
    }
    if (message == WM_LBUTTONUP && (draggedFile || pressedFile >= 0))
    {
        auto index = pressedFile;
        pressedFile = -1;
        ReleaseCapture();
        if (!draggedFile && index >= 0)
            fileAction(1000 + index);
        draggedFile = false;
        return 0;
    }
    if (message == WM_LBUTTONUP)
    {
        if (handleDragging)
        {
            handleDragging = false;
            ReleaseCapture();
            settings.buttonX = handleX;
            settings.buttonY = handleY;
            settings.saveOptions();
            if (std::abs(GET_X_LPARAM(l) - handlePress.x) + std::abs(GET_Y_LPARAM(l) - handlePress.y) < 5)
                click(menuHandle);
        }
        else
        {
            float x = GET_X_LPARAM(l) * 96.f / dpi, y = GET_Y_LPARAM(l) * 96.f / dpi;
            for (auto hit = hits.rbegin(); hit != hits.rend(); ++hit)
                if (hit->rect.contains(x, y))
                {
                    click(hit->id);
                    break;
                }
        }
        return 0;
    }
    if (message == WM_MOUSEWHEEL && (!connected || menu))
    {
        POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(window, &point);
        if (connected && !pageSettings && !pageDevelopment && fileArea.contains(point.x * 96.f / dpi, point.y * 96.f / dpi))
        {
            fileScroll = std::clamp(
                fileScroll - GET_WHEEL_DELTA_WPARAM(w) / 3.f, 0.f,
                std::max(0.f, (fileEntries.size() + (folderPath.empty() ? 0 : 1)) * 44.f - fileArea.h));
            InvalidateRect(window, nullptr, FALSE);
        }
        else
        {
            float maximum = pageDevelopment ? std::max(0.f, 870.f-height) : pageSettings ? 180.f : 120.f;
            scroll = std::clamp(scroll - GET_WHEEL_DELTA_WPARAM(w) / 3.f, 0.f, maximum);
            layout();
        }
        return 0;
    }
    if (message == WM_KEYDOWN && w == VK_F11)
    {
        toggleFullscreen();
        return 0;
    }
    if (message == WM_APP + 13)
    {
        toggleFullscreen();
        return 0;
    }
    if (message == WM_ACTIVATE)
    {
        if (LOWORD(w) == WA_INACTIVE)
            suspendInput(true);
        else if (connected && !menu)
            focusVideo();
    }
    if (message == WM_TIMER)
    {
        if (connected)
        {
#ifdef ARCSEC_DEVELOPMENT_UI
            performanceView.sample(video);
#endif
            InvalidateRect(window, nullptr, FALSE);
        }
        else if (!connecting && GetTickCount64() % 5000 < 1100)
            probe();
        return 0;
    }
    if (message == eventMessage)
    {
        std::unique_ptr<Event> value(reinterpret_cast<Event *>(l));
        handleEvent(std::move(*value));
        return 0;
    }
    if (message == WM_CLOSE)
    {
        if (settings.background && !exitRequested)
        {
            hideAfterDisconnect = connected || connecting;
            disconnect();
            ShowWindow(window, SW_HIDE);
            return 0;
        }
        closing = true;
        disconnect();
        if (connectionThread.joinable())
            connectionThread.join();
        video = nullptr;
        finishStream();
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY)
    {
        folderDrop.reset();
        KillTimer(window, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

} // namespace arcsec
