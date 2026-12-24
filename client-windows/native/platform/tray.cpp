#include "tray.h"
#include <windowsx.h>

namespace arcsec
{
Tray::~Tray()
{
    if (icon.hWnd)
        Shell_NotifyIconW(NIM_DELETE, &icon);
}
void Tray::attach(HWND window)
{
    icon.cbSize = sizeof(icon);
    icon.hWnd = window;
    icon.uID = 1;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    icon.uCallbackMessage = callback;
    icon.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
    wcscpy_s(icon.szTip, L"Arcsec");
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    restore();
}
void Tray::restore()
{
    Shell_NotifyIconW(NIM_ADD, &icon);
    icon.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &icon);
}
void Tray::menu()
{
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_OWNERDRAW, openCommand, L"Open Arcsec");
    AppendMenuW(menu, MF_OWNERDRAW, quitCommand, L"Quit");
    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(icon.hWnd);
    auto selected = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, point.x, point.y, 0,
                                   icon.hWnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(icon.hWnd, WM_NULL, 0, 0);
    if (selected)
        PostMessageW(icon.hWnd, WM_COMMAND, selected, 0);
}
bool Tray::message(UINT message, WPARAM w, LPARAM l)
{
    if (taskbarCreated && message == taskbarCreated)
    {
        restore();
        return true;
    }
    if (message == callback)
    {
        auto event = LOWORD(l);
        if (event == NIN_SELECT || event == NIN_KEYSELECT)
            PostMessageW(icon.hWnd, WM_COMMAND, openCommand, 0);
        else if (event == WM_CONTEXTMENU)
            menu();
        return true;
    }
    if (message == WM_MEASUREITEM && w == 0)
    {
        auto item = reinterpret_cast<MEASUREITEMSTRUCT *>(l);
        if (item->CtlType != ODT_MENU)
            return false;
        item->itemWidth = 170;
        item->itemHeight = 34;
        return true;
    }
    if (message == WM_DRAWITEM && w == 0)
    {
        auto item = reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (item->CtlType != ODT_MENU)
            return false;
        auto brush = CreateSolidBrush(item->itemState & ODS_SELECTED ? RGB(60, 69, 81) : RGB(29, 33, 39));
        FillRect(item->hDC, &item->rcItem, brush);
        DeleteObject(brush);
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, RGB(237, 241, 247));
        RECT rect = item->rcItem;
        rect.left += 14;
        DrawTextW(item->hDC, item->itemID == openCommand ? L"Open Arcsec" : L"Quit", -1, &rect,
                  DT_SINGLELINE | DT_VCENTER);
        return true;
    }
    return false;
}
} // namespace arcsec
