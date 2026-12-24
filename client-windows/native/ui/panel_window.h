#pragma once
#include <windows.h>

namespace arcsec
{
void restorePanel(HWND panel, LONG_PTR style, LONG_PTR extendedStyle, const RECT &bounds, bool show);
}
