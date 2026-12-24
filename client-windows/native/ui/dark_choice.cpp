#include "dark_choice.h"
#include <commctrl.h>
#include <string>
#include <uxtheme.h>

namespace arcsec
{
namespace
{
void text(HDC context, HWND window, RECT rect, int index)
{
    auto length = SendMessageW(window, CB_GETLBTEXTLEN, index, 0);
    if (length < 0)
        return;
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    SendMessageW(window, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(value.data()));
    auto font = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
    auto previous = SelectObject(context, font);
    SetBkMode(context, TRANSPARENT);
    SetTextColor(context, RGB(237, 241, 247));
    rect.left += 12;
    rect.right -= 10;
    DrawTextW(context, value.c_str(), static_cast<int>(length), &rect,
              DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(context, previous);
}
LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR)
{
    if (message == WM_PAINT)
    {
        PAINTSTRUCT paint{};
        auto context = BeginPaint(window, &paint);
        RECT rect{};
        GetClientRect(window, &rect);
        auto brush = CreateSolidBrush(RGB(48, 54, 64));
        FillRect(context, &rect, brush);
        DeleteObject(brush);
        RECT label = rect;
        label.right -= 30;
        text(context, window, label, static_cast<int>(SendMessageW(window, CB_GETCURSEL, 0, 0)));
        auto pen = CreatePen(PS_SOLID, 1, RGB(152, 165, 182));
        auto previous = SelectObject(context, pen);
        int x = rect.right - 18, y = (rect.bottom - rect.top) / 2;
        MoveToEx(context, x - 4, y - 2, nullptr);
        LineTo(context, x, y + 2);
        LineTo(context, x + 4, y - 2);
        SelectObject(context, previous);
        DeleteObject(pen);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window, procedure, 1);
    auto result = DefSubclassProc(window, message, w, l);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == CB_SETCURSEL || message == WM_ENABLE)
        InvalidateRect(window, nullptr, FALSE);
    return result;
}
} // namespace
void darkChoice(HWND window)
{
    SetWindowTheme(window, L"", L"");
    SetWindowSubclass(window, procedure, 1, 0);
    SendMessageW(window, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), MulDiv(30, GetDpiForWindow(window), 96));
    SendMessageW(window, CB_SETITEMHEIGHT, 0, MulDiv(30, GetDpiForWindow(window), 96));
}
bool drawChoice(UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_MEASUREITEM && w)
    {
        auto item = reinterpret_cast<MEASUREITEMSTRUCT *>(l);
        if (item->CtlType == ODT_COMBOBOX)
        {
            item->itemHeight = 30;
            return true;
        }
    }
    if (message == WM_DRAWITEM && w)
    {
        auto item = reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (item->CtlType != ODT_COMBOBOX)
            return false;
        auto brush = CreateSolidBrush(item->itemState & ODS_SELECTED ? RGB(60, 69, 81) : RGB(29, 33, 39));
        FillRect(item->hDC, &item->rcItem, brush);
        DeleteObject(brush);
        if (item->itemID != static_cast<UINT>(-1))
            text(item->hDC, item->hwndItem, item->rcItem, static_cast<int>(item->itemID));
        return true;
    }
    return false;
}
} // namespace arcsec
