#include "stream_view.h"
#include "platform/text.h"
#include "services/window_catalog.h"
#include <algorithm>
#include <cmath>
#include <dwmapi.h>
#include <windowsx.h>

namespace arcsec
{
StreamView::StreamView(Events callbacks) : events(std::move(callbacks))
{
}
StreamView::~StreamView()
{
    close();
}
HWND StreamView::create(HWND surface, double horizontal, double vertical, bool fill, bool visible,
                        HWND placementAnchor)
{
    showing = visible;
    video = surface;
    x = horizontal;
    y = vertical;
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = procedure;
    type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    type.hIcon = LoadIconW(type.hInstance, MAKEINTRESOURCEW(101));
    type.lpszClassName = L"ArcsecNativeStream";
    RegisterClassW(&type);
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(placementAnchor, MONITOR_DEFAULTTOPRIMARY), &monitor))
        throw std::runtime_error("Cannot read stream monitor");
    auto dpi = placementAnchor ? GetDpiForWindow(placementAnchor) : 96;
    int width = std::min<int>(MulDiv(1280, dpi, 96), monitor.rcWork.right - monitor.rcWork.left);
    int height = std::min<int>(MulDiv(800, dpi, 96), monitor.rcWork.bottom - monitor.rcWork.top);
    int left = monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2;
    int top = monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2;
    window = CreateWindowExW(0, type.lpszClassName, L"Arcsec", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             left, top, width, height, nullptr, nullptr, type.hInstance, this);
    if (!window)
        throw std::runtime_error("Cannot create stream window");
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    type.lpszClassName = L"ArcsecNativeStreamButton";
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&type);
    button = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, type.lpszClassName,
                             L"Arcsec menu", WS_POPUP, 0, 0, 44, 44, window, nullptr, type.hInstance, this);
    if (!button)
        throw std::runtime_error("Cannot create stream controls");
    SetLastError(0);
    if (!SetParent(video, window) && GetLastError())
        throw std::runtime_error("Cannot attach video window");
    if (fill)
        toggleFullscreen();
    if (showing)
        ShowWindow(window, SW_SHOW);
    layout();
    focus();
    return window;
}
void StreamView::close()
{
    // The child process closes its video HWND before this owner is destroyed.
    video = nullptr;
    if (button)
    {
        DestroyWindow(button);
        button = nullptr;
    }
    if (window)
    {
        DestroyWindow(window);
        window = nullptr;
    }
    canvas.bind(nullptr);
    target.Reset();
    fullscreen = false;
}
LRESULT CALLBACK StreamView::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<StreamView *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<StreamView *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        try
        {
            return self->message(handle, message, w, l);
        }
        catch (const std::exception &failure)
        {
            log(wide(failure.what()));
            if (self->events.disconnect)
                self->events.disconnect();
            return 0;
        }
    return DefWindowProcW(handle, message, w, l);
}
void StreamView::layout()
{
    if (!window || !button)
        return;
    RECT area{};
    GetClientRect(window, &area);
    if (video)
        SetWindowPos(video, nullptr, 0, 0, area.right, area.bottom,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    UINT dpi = GetDpiForWindow(window);
    int size = MulDiv(44, dpi, 96);
    POINT origin{area.left, area.top};
    ClientToScreen(window, &origin);
    SetWindowPos(button, HWND_TOP, origin.x + static_cast<int>(x * std::max(0L, area.right - size)),
                 origin.y + static_cast<int>(y * std::max(0L, area.bottom - size)), size, size,
                 SWP_NOACTIVATE);
    int corners = MulDiv(20, dpi, 96);
    SetWindowRgn(button, CreateRoundRectRgn(0, 0, size + 1, size + 1, corners, corners), TRUE);
    auto active = GetForegroundWindow();
    bool visible =
        showing && !IsIconic(window) && (active == window || GetWindow(active, GW_OWNER) == window);
    ShowWindow(button, visible ? SW_SHOWNA : SW_HIDE);
    opacity();
    InvalidateRect(button, nullptr, FALSE);
}
void StreamView::opacity()
{
    if (button)
        SetLayeredWindowAttributes(button, 0, (menu || hover || dragging) ? 255 : 140, LWA_ALPHA);
}
void StreamView::paintButton()
{
    PAINTSTRUCT paint{};
    BeginPaint(button, &paint);
    RECT area{};
    GetClientRect(button, &area);
    auto dpi = static_cast<float>(GetDpiForWindow(button));
    if (!target)
    {
        check(canvas.factory()->CreateHwndRenderTarget(
                  D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                               D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE),
                                               dpi, dpi),
                  D2D1::HwndRenderTargetProperties(button, D2D1::SizeU(area.right, area.bottom)), &target),
              "Cannot draw stream controls");
        canvas.bind(target.Get());
    }
    target->BeginDraw();
    canvas.clear(0x242b33);
    canvas.logo({5, 5, 34, 34});
    if (target->EndDraw() == D2DERR_RECREATE_TARGET)
    {
        canvas.bind(nullptr);
        target.Reset();
    }
    EndPaint(button, &paint);
}
void StreamView::menuOpen(bool open)
{
    menu = open;
    if (window)
    {
        if (open)
            SetPropW(window, L"ArcsecMenuOpen", reinterpret_cast<HANDLE>(1));
        else
            RemovePropW(window, L"ArcsecMenuOpen");
    }
    if (video)
        PostMessageW(video, WM_APP + 14, open ? 1 : 0, 0);
    opacity();
    layout();
    if (!open)
        focus();
}
void StreamView::focus()
{
    if (!window || menu || !showing)
        return;
    activateWindow({window, GetCurrentProcessId(), 0, {}, {}});
    if (video)
    {
        PostMessageW(video, WM_APP + 14, 0, 0);
        SetFocus(video);
    }
}
void StreamView::positionMenu(HWND panel)
{
    if (!window)
        return;
    RECT area{};
    GetClientRect(window, &area);
    POINT origin{};
    ClientToScreen(window, &origin);
    int dpi = static_cast<int>(GetDpiForWindow(window));
    int width = std::min<int>(area.right, MulDiv(960, dpi, 96)),
        height = std::min<int>(area.bottom, MulDiv(740, dpi, 96));
    SetWindowPos(panel, HWND_TOP, origin.x + (area.right - width) / 2, origin.y + (area.bottom - height) / 2,
                 width, height, SWP_FRAMECHANGED);
    int radius = MulDiv(18, dpi, 96);
    SetWindowRgn(panel, CreateRoundRectRgn(0, 0, width + 1, height + 1, radius, radius), TRUE);
    SetWindowPos(button, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
void StreamView::toggleFullscreen()
{
    if (!window)
        return;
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
    if (fullscreen)
        SetPropW(window, L"ArcsecFullscreen", reinterpret_cast<HANDLE>(1));
    else
        RemovePropW(window, L"ArcsecFullscreen");
    layout();
}
LRESULT StreamView::message(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_COPYDATA && handle == window && reinterpret_cast<HWND>(w) == video)
    {
        auto data = reinterpret_cast<COPYDATASTRUCT *>(l);
        if (data && data->dwData == 0x41524450 && data->lpData && data->cbData <= 1024 * 1024 && events.drop)
            return events.drop({static_cast<const std::byte *>(data->lpData), data->cbData})
                       ? DROPEFFECT_COPY
                       : DROPEFFECT_NONE;
        return DROPEFFECT_NONE;
    }
    if (message == WM_ERASEBKGND)
        return 1;
    if (handle == button)
    {
        if (message == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (message == WM_PAINT)
        {
            paintButton();
            return 0;
        }
        if (message == WM_SIZE && target)
        {
            RECT area{};
            GetClientRect(button, &area);
            target->Resize(D2D1::SizeU(area.right, area.bottom));
            return 0;
        }
        if (message == WM_MOUSEMOVE)
        {
            if (dragging)
            {
                POINT point{};
                GetCursorPos(&point);
                RECT area{};
                GetClientRect(window, &area);
                RECT control{};
                GetWindowRect(button, &control);
                x = std::clamp(startX + double(point.x - press.x) /
                                            std::max(1L, area.right - (control.right - control.left)),
                               0., 1.);
                y = std::clamp(startY + double(point.y - press.y) /
                                            std::max(1L, area.bottom - (control.bottom - control.top)),
                               0., 1.);
                layout();
            }
            hover = true;
            opacity();
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, button, 0};
            TrackMouseEvent(&tracking);
            return 0;
        }
        if (message == WM_MOUSELEAVE)
        {
            hover = false;
            opacity();
            return 0;
        }
        if (message == WM_LBUTTONDOWN)
        {
            GetCursorPos(&press);
            startX = x;
            startY = y;
            dragging = true;
            SetCapture(button);
            return 0;
        }
        if (message == WM_CAPTURECHANGED)
        {
            dragging = false;
            opacity();
            return 0;
        }
        if (message == WM_LBUTTONUP && dragging)
        {
            POINT point{};
            GetCursorPos(&point);
            dragging = false;
            ReleaseCapture();
            if (events.positionChanged)
                events.positionChanged();
            if (std::abs(point.x - press.x) + std::abs(point.y - press.y) < 5 && events.toggleMenu)
                events.toggleMenu();
            opacity();
            return 0;
        }
    }
    else
    {
        if (message == WM_SIZE || message == WM_MOVE)
        {
            layout();
            return 0;
        }
        if (message == WM_ACTIVATE)
        {
            layout();
            if (LOWORD(w) != WA_INACTIVE && !menu)
                focus();
            else if (video)
                PostMessageW(video, WM_APP + 14, 1, 0);
            return 0;
        }
        if (message == WM_DPICHANGED)
        {
            auto rect = reinterpret_cast<RECT *>(l);
            SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
                         rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
            if (target)
                target->SetDpi(HIWORD(w), HIWORD(w));
            layout();
            return 0;
        }
        if (message == WM_APP + 13 || (message == WM_KEYDOWN && w == VK_F11))
        {
            toggleFullscreen();
            return 0;
        }
        if (message == WM_CLOSE)
        {
            if (events.disconnect)
                events.disconnect();
            return 0;
        }
    }
    return DefWindowProcW(handle, message, w, l);
}
} // namespace arcsec
