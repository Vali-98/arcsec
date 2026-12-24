#include "panel_window.h"

namespace arcsec
{
void restorePanel(HWND panel, LONG_PTR style, LONG_PTR extendedStyle, const RECT &bounds, bool show)
{
    ShowWindow(panel, SW_HIDE);
    SetWindowLongPtrW(panel, GWLP_HWNDPARENT, 0);
    // Let the window manager perform the visibility transition after its owner changes.
    SetWindowLongPtrW(panel, GWL_STYLE, style & ~WS_VISIBLE);
    SetWindowLongPtrW(panel, GWL_EXSTYLE, extendedStyle);
    SetWindowRgn(panel, nullptr, TRUE);
    SetWindowPos(panel, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                 bounds.bottom - bounds.top,
                 SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : 0));
    if (show)
        ShowWindow(panel, SW_SHOWNOACTIVATE);
}
} // namespace arcsec
