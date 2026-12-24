#include "latency_badge.h"
#include "platform/text.h"
#include <cmath>

namespace arcsec
{
LatencyBadge::LatencyBadge(HWND parent, HWND surface) : owner(parent), video(surface)
{
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecNativeLatencyBadge";
    type.lpfnWndProc = procedure;
    RegisterClassW(&type);
    window =
        CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                        type.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, type.hInstance, this);
    if (!window)
        throw std::runtime_error("Cannot create latency indicator");
    SetTimer(window, 1, 100, nullptr);
}
LatencyBadge::~LatencyBadge()
{
    if (window)
        DestroyWindow(window);
}
void LatencyBadge::update()
{
    auto now = GetTickCount64();
    if (now - sampled >= 1000)
    {
        sampled = now;
        auto milliseconds = static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(GetPropW(video, L"ArcsecRTT")));
        if (milliseconds)
        {
            high = milliseconds >= 60 ? std::min(high + 1, 2u) : 0;
            low = milliseconds <= 40 ? std::min(low + 1, 3u) : 0;
            if (high >= 2)
                bad = true;
            if (low >= 3)
                bad = false;
        }
    }
    auto active = GetForegroundWindow();
    if (!bad || IsIconic(owner) || (active != owner && GetWindow(active, GW_OWNER) != owner))
    {
        ShowWindow(window, SW_HIDE);
        return;
    }
    UINT dpi = GetDpiForWindow(owner);
    int size = MulDiv(44, dpi, 96), margin = MulDiv(32, dpi, 96);
    POINT point{};
    ClientToScreen(owner, &point);
    SetWindowPos(window, HWND_TOP, point.x + margin, point.y + margin, size, size,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    int corners = MulDiv(20, dpi, 96);
    SetWindowRgn(window, CreateRoundRectRgn(0, 0, size + 1, size + 1, corners, corners), TRUE);
    auto alpha = static_cast<BYTE>(235 + 16 * std::sin(now * 0.004));
    SetLayeredWindowAttributes(window, 0, alpha, LWA_ALPHA);
    if (target)
    {
        target->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
        target->Resize(D2D1::SizeU(size, size));
    }
    InvalidateRect(window, nullptr, FALSE);
}
void LatencyBadge::paint()
{
    PAINTSTRUCT paint{};
    BeginPaint(window, &paint);
    RECT area{};
    GetClientRect(window, &area);
    float dpi = static_cast<float>(GetDpiForWindow(window));
    if (!target)
    {
        check(canvas.factory()->CreateHwndRenderTarget(
                  D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                               D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE),
                                               dpi, dpi),
                  D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(area.right, area.bottom)), &target),
              "Cannot draw latency indicator");
        canvas.bind(target.Get());
    }
    target->BeginDraw();
    canvas.clear(0x534328);
    canvas.icon(L"wifi", {9, 9, 26, 26}, 0xc99b4d);
    if (target->EndDraw() == D2DERR_RECREATE_TARGET)
    {
        canvas.bind(nullptr);
        target.Reset();
    }
    EndPaint(window, &paint);
}
LRESULT CALLBACK LatencyBadge::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<LatencyBadge *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<LatencyBadge *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        self->window = handle;
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        try
        {
            if (message == WM_PAINT)
            {
                self->paint();
                return 0;
            }
            if (message == WM_TIMER)
            {
                self->update();
                return 0;
            }
            if (message == WM_ERASEBKGND)
                return 1;
            if (message == WM_NCHITTEST)
                return HTTRANSPARENT;
            if (message == WM_MOUSEACTIVATE)
                return MA_NOACTIVATE;
        }
        catch (...)
        {
            ShowWindow(handle, SW_HIDE);
            return 0;
        }
    return DefWindowProcW(handle, message, w, l);
}
} // namespace arcsec
