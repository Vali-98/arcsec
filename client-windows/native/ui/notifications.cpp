#include "notifications.h"
#include "platform/text.h"
#include <algorithm>

namespace arcsec
{
Notifications::Notifications(HWND parent) : owner(parent)
{
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecNativeNotifications";
    type.lpfnWndProc = procedure;
    RegisterClassW(&type);
    window =
        CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                        type.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, parent, nullptr, type.hInstance, this);
    if (!window)
        throw std::runtime_error("Cannot create stream notifications");
    SetLayeredWindowAttributes(window, 0, 0, LWA_ALPHA);
}
Notifications::~Notifications()
{
    if (window)
        DestroyWindow(window);
}
void Notifications::notice(std::wstring message, bool error)
{
    SetTimer(window, 1, 16, nullptr);
    auto now = GetTickCount64();
    if (text.empty())
        started = now;
    text = std::move(message);
    failed = error;
    copying = false;
    until = GetTickCount64() + (error ? 9000 : 2500);
    position();
    InvalidateRect(window, nullptr, FALSE);
}
void Notifications::transfer(std::wstring message, uint64_t copied, uint64_t total)
{
    SetTimer(window, 1, 16, nullptr);
    if (text.empty())
        started = GetTickCount64();
    text = std::move(message);
    failed = false;
    copying = true;
    progress = total ? std::min(1.f, static_cast<float>(copied) / total) : 0;
    until = 0;
    position();
    InvalidateRect(window, nullptr, FALSE);
}
void Notifications::finish(bool success)
{
    if (!copying)
        return;
    if (success)
        dismissTransfer();
    else
        notice(L"Copy canceled", true);
}
void Notifications::dismissTransfer()
{
    if (!copying)
        return;
    copying = false;
    text.clear();
    until = 0;
    KillTimer(window, 1);
    ShowWindow(window, SW_HIDE);
}
void Notifications::update()
{
    if (until && GetTickCount64() >= until)
    {
        text.clear();
        until = 0;
        KillTimer(window, 1);
    }
    position();
    if (!text.empty() && IsWindowVisible(window))
        InvalidateRect(window, nullptr, FALSE);
}
void Notifications::position()
{
    auto now = GetTickCount64();
    float opacity = std::min(1.f, static_cast<float>(now - started) / 160.f);
    if (until)
        opacity =
            std::min(opacity, until > now ? std::min(1.f, static_cast<float>(until - now) / 200.f) : 0.f);
    opacity = opacity * opacity * (3 - 2 * opacity);
    SetLayeredWindowAttributes(window, 0, static_cast<BYTE>(255 * opacity), LWA_ALPHA);
    auto active = GetForegroundWindow();
    bool visible =
        !text.empty() && IsWindowVisible(owner) && !IsIconic(owner) &&
        (active == owner || GetAncestor(active, GA_ROOT) == owner ||
         GetAncestor(active, GA_ROOTOWNER) == owner);
    if (!visible)
    {
        ShowWindow(window, SW_HIDE);
        return;
    }
    RECT area{};
    GetClientRect(owner, &area);
    POINT point{};
    ClientToScreen(owner, &point);
    UINT dpi = GetDpiForWindow(owner);
    int width = std::min<int>(area.right, MulDiv(460, dpi, 96)), height = MulDiv(copying ? 66 : 48, dpi, 96);
    RECT previous{};
    GetWindowRect(window, &previous);
    int x = point.x + (area.right - width) / 2, y = point.y + MulDiv(30, dpi, 96);
    bool resized = previous.right - previous.left != width || previous.bottom - previous.top != height;
    if (resized || previous.left != x || previous.top != y || !IsWindowVisible(window))
        SetWindowPos(window, HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (resized)
        SetWindowRgn(
            window, CreateRoundRectRgn(0, 0, width + 1, height + 1, MulDiv(14, dpi, 96), MulDiv(14, dpi, 96)),
            TRUE);
}
void Notifications::paint()
{
    PAINTSTRUCT paint{};
    BeginPaint(window, &paint);
    try
    {
        draw(paint.hdc);
    }
    catch (...)
    {
        EndPaint(window, &paint);
        throw;
    }
    EndPaint(window, &paint);
}
void Notifications::draw(HDC dc)
{
    RECT area{};
    GetClientRect(window, &area);
    if (area.right <= 0 || area.bottom <= 0)
        return;
    float dpi = static_cast<float>(GetDpiForWindow(window));
    if (!target)
    {
        // Layered popups use GDI redirection. Draw into that DC rather than
        // presenting an HWND swap surface behind the layered window.
        auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), dpi, dpi);
        check(canvas.factory()->CreateDCRenderTarget(&properties, &target),
              "Cannot draw notification");
        canvas.bind(target.Get());
    }
    target->SetDpi(dpi, dpi);
    check(target->BindDC(dc, &area), "Cannot bind notification drawing surface");
    target->BeginDraw();
    canvas.clear(failed ? 0x692f39 : 0x24486a);
    float width = area.right * 96 / dpi;
    canvas.text(text, {18, 3, width - 36, 42}, 14, theme::text, true, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (copying)
    {
        canvas.box({18, 49, width - 36, 4}, 0x42627f, 2);
        canvas.box({18, 49, (width - 36) * progress, 4}, theme::accent, 2);
    }
    auto result = target->EndDraw();
    if (result == D2DERR_RECREATE_TARGET)
    {
        canvas.bind(nullptr);
        target.Reset();
    }
    else
        check(result, "Cannot paint notification");
}
LRESULT CALLBACK Notifications::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<Notifications *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<Notifications *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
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
            if (message == WM_PRINTCLIENT)
            {
                self->draw(reinterpret_cast<HDC>(w));
                return 0;
            }
            if (message == WM_ERASEBKGND)
                return 1;
            if (message == WM_TIMER)
            {
                self->update();
                return 0;
            }
            if (message == WM_NCHITTEST)
                return HTTRANSPARENT;
            if (message == WM_MOUSEACTIVATE)
                return MA_NOACTIVATE;
        }
        catch (const std::exception &failure)
        {
            log(L"Notification: " + wide(failure.what()));
            ShowWindow(handle, SW_HIDE);
            return 0;
        }
    return DefWindowProcW(handle, message, w, l);
}
} // namespace arcsec
