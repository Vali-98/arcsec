#pragma once
#include <windows.h>

inline bool outsideDragBoundary(const RECT &area, POINT point, int bottomPadding)
{
    return point.x < area.left || point.x >= area.right || point.y < area.top ||
           point.y >= area.bottom + bottomPadding;
}
inline int dragBottomPadding(HWND video)
{
    return GetPropW(GetAncestor(video, GA_ROOT), L"ArcsecFullscreen")
               ? 0
               : MulDiv(48, GetDpiForWindow(video), 96);
}
