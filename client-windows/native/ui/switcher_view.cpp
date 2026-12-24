#include "switcher_view.h"
#include "platform/text.h"
#include <algorithm>
#include <cmath>
#include <wincrypt.h>
#include <windowsx.h>

namespace arcsec
{
SwitcherView::SwitcherView()
{
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecNativeSwitcher";
    type.lpfnWndProc = procedure;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassW(&type);
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, type.lpszClassName,
                             L"Arcsec", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, type.hInstance, this);
    if (!window)
        throw std::runtime_error("Cannot create window switcher");
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging)),
          "Cannot initialize previews");
}
SwitcherView::~SwitcherView()
{
    dismiss();
    if (window)
        DestroyWindow(window);
}
void SwitcherView::clearThumbnails()
{
    for (auto item : thumbnails)
        DwmUnregisterThumbnail(item);
    thumbnails.clear();
}
void SwitcherView::dismiss()
{
    ShowWindow(window, SW_HIDE);
    KillTimer(window, 1);
    clearThumbnails();
    entries.clear();
    tiles.clear();
    previews.clear();
    images.clear();
    hovered = -1;
}
void SwitcherView::present(const std::vector<SwitchWindow> &values, size_t selection, bool alphabetical)
{
    bool changed = list != alphabetical || entries.size() != values.size();
    if (!changed)
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i].key() != entries[i].key())
            {
                changed = true;
                break;
            }
    index = selection;
    entries = values;
    list = alphabetical;
    if (entries.empty())
    {
        dismiss();
        return;
    }
    if (changed || !IsWindowVisible(window) ||
        std::none_of(tiles.begin(), tiles.end(), [&](const auto &tile) { return tile.first == index; }))
        layout();
    ShowWindow(window, SW_SHOWNOACTIVATE);
    SetTimer(window, 1, 30, nullptr);
    hover();
    InvalidateRect(window, nullptr, FALSE);
}
void SwitcherView::layout()
{
    clearThumbnails();
    tiles.clear();
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor);
    // Create at the primary monitor before reading DPI; launcher focus may be elsewhere.
    SetWindowPos(window, nullptr, monitor.rcWork.left, monitor.rcWork.top, 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    dpi = GetDpiForWindow(window);
    float scale = dpi / 96.f;
    float available = (monitor.rcWork.right - monitor.rcWork.left) / scale - 80;
    int columns =
        list ? 1
             : std::max(1, std::min<int>(static_cast<int>(entries.size()),
                                         static_cast<int>((std::min(1800.f, available) - 32) / 262)));
    float tileWidth = list ? std::min(660.f, available - 32) : 250.f, tileHeight = list ? 54.f : 188.f;
    int rows = static_cast<int>((entries.size() + columns - 1) / columns),
        visibleRows = std::max(
            1, std::min(rows,
                        static_cast<int>(((monitor.rcWork.bottom - monitor.rcWork.top) / scale - 100 - 32) /
                                         (tileHeight + 12))));
    int firstRow =
        std::clamp(static_cast<int>(index) / columns - visibleRows / 2, 0, std::max(0, rows - visibleRows));
    width = 32 + columns * (tileWidth + 12) - 12;
    height = 32 + visibleRows * (tileHeight + 12) - 12;
    int pixelWidth = static_cast<int>(std::ceil(width * scale)),
        pixelHeight = static_cast<int>(std::ceil(height * scale));
    SetWindowPos(window, HWND_TOPMOST,
                 monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - pixelWidth) / 2,
                 monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - pixelHeight) / 2,
                 pixelWidth, pixelHeight, SWP_NOACTIVATE);
    SetWindowRgn(
        window,
        CreateRoundRectRgn(0, 0, pixelWidth + 1, pixelHeight + 1, MulDiv(22, dpi, 96), MulDiv(22, dpi, 96)),
        TRUE);
    if (target)
    {
        target->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
        target->Resize(D2D1::SizeU(pixelWidth, pixelHeight));
    }
    for (int row = firstRow; row < firstRow + visibleRows; ++row)
        for (int column = 0; column < columns; ++column)
        {
            size_t item = static_cast<size_t>(row * columns + column);
            if (item >= entries.size())
                break;
            Rect tile{16 + column * (tileWidth + 12), 16 + (row - firstRow) * (tileHeight + 12), tileWidth,
                      tileHeight};
            tiles.emplace_back(item, tile);
            if (list || entries[item].remote)
                continue;
            HTHUMBNAIL thumbnail = nullptr;
            if (FAILED(DwmRegisterThumbnail(window, entries[item].window, &thumbnail)))
                continue;
            thumbnails.push_back(thumbnail);
            SIZE source{};
            DwmQueryThumbnailSourceSize(thumbnail, &source);
            float factor =
                std::min((tileWidth - 20) / std::max(1L, source.cx), 126.f / std::max(1L, source.cy));
            float w = source.cx * factor, h = source.cy * factor;
            DWM_THUMBNAIL_PROPERTIES properties{};
            properties.dwFlags =
                DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
            properties.fVisible = TRUE;
            properties.opacity = 255;
            properties.fSourceClientAreaOnly = FALSE;
            float x = tile.x + (tileWidth - w) / 2, y = tile.y + 40 + (126 - h) / 2;
            properties.rcDestination = {static_cast<LONG>(x * scale), static_cast<LONG>(y * scale),
                                        static_cast<LONG>((x + w) * scale),
                                        static_cast<LONG>((y + h) * scale)};
            DwmUpdateThumbnailProperties(thumbnail, &properties);
        }
}
void SwitcherView::preview(unsigned id, std::string_view encoded)
{
    if (encoded.empty() || encoded.size() > 3 * 1024 * 1024 ||
        std::none_of(entries.begin(), entries.end(), [&](const auto &entry) { return entry.remote == id; }))
        return;
    DWORD size = 0;
    if (!CryptStringToBinaryA(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                              nullptr, &size, nullptr, nullptr) ||
        size > 2 * 1024 * 1024)
        return;
    std::vector<std::byte> bytes(size);
    if (!CryptStringToBinaryA(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                              reinterpret_cast<BYTE *>(bytes.data()), &size, nullptr, nullptr))
        return;
    previews[id] = std::move(bytes);
    images.erase(id);
    InvalidateRect(window, nullptr, FALSE);
}
void SwitcherView::paint()
{
    PAINTSTRUCT paint{};
    BeginPaint(window, &paint);
    if (!target)
    {
        RECT area{};
        GetClientRect(window, &area);
        check(canvas.factory()->CreateHwndRenderTarget(
                  D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                               D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE),
                                               static_cast<float>(dpi), static_cast<float>(dpi)),
                  D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(area.right, area.bottom)), &target),
              "Cannot draw window switcher");
        canvas.bind(target.Get());
    }
    target->BeginDraw();
    canvas.clear(0x171b21);
    for (auto [item, tile] : tiles)
    {
        const auto &entry = entries[item];
        canvas.box(tile, item == index ? 0x303c4a : 0x20262e, 9);
        if (item == index)
            canvas.outline(tile, theme::accent, 9, 2);
        else if (entry.remote)
            canvas.outline(tile, 0x5d7b9b, 9, 1.5f);
        float inset = entry.remote ? 55.f : 12.f;
        if (entry.remote)
        {
            canvas.box({tile.x + 9, tile.y + 10, 38, 22}, 0x3c536a, 5);
            canvas.text(L"Mac", {tile.x + 9, tile.y + 10, 38, 22}, 11, theme::text, true,
                        DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        canvas.text(entry.title.empty() ? entry.app : entry.title,
                    {tile.x + inset, tile.y + 7, tile.w - inset - 36, 26}, 13, theme::text, true);
        if (!list)
        {
            auto found = previews.find(entry.remote);
            if (entry.remote && found != previews.end() && !images.contains(entry.remote))
            {
                ComPtr<IWICStream> stream;
                ComPtr<IWICBitmapDecoder> decoder;
                ComPtr<IWICBitmapFrameDecode> frame;
                ComPtr<IWICFormatConverter> converter;
                if (SUCCEEDED(imaging->CreateStream(&stream)) &&
                    SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE *>(found->second.data()),
                                                           static_cast<DWORD>(found->second.size()))) &&
                    SUCCEEDED(imaging->CreateDecoderFromStream(stream.Get(), nullptr,
                                                               WICDecodeMetadataCacheOnLoad, &decoder)) &&
                    SUCCEEDED(decoder->GetFrame(0, &frame)))
                {
                    UINT w = 0, h = 0;
                    frame->GetSize(&w, &h);
                    if (w && h && w <= 4096 && h <= 4096 &&
                        SUCCEEDED(imaging->CreateFormatConverter(&converter)) &&
                        SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                                        WICBitmapDitherTypeNone, nullptr, 0,
                                                        WICBitmapPaletteTypeCustom)))
                        target->CreateBitmapFromWicBitmap(converter.Get(), &images[entry.remote]);
                }
            }
            auto image = images.find(entry.remote);
            if (image != images.end() && image->second)
            {
                auto size = image->second->GetSize();
                float factor = std::min((tile.w - 20) / size.width, 126.f / size.height);
                canvas.image(image->second.Get(), {tile.x + (tile.w - size.width * factor) / 2,
                                                   tile.y + 40 + (126 - size.height * factor) / 2,
                                                   size.width * factor, size.height * factor});
            }
            canvas.text(entry.app, {tile.x + 12, tile.y + 163, tile.w - 24, 21}, 11, theme::muted);
        }
        else
            canvas.text(entry.app, {tile.x + inset, tile.y + 29, tile.w - inset - 12, 19}, 11, theme::muted);
        if (hovered == static_cast<int>(item))
        {
            canvas.box({tile.x + tile.w - 32, tile.y + 7, 24, 24}, theme::hover, 12);
            canvas.icon(L"close", {tile.x + tile.w - 29, tile.y + 10, 18, 18}, theme::text);
        }
    }
    if (target->EndDraw() == D2DERR_RECREATE_TARGET)
    {
        canvas.bind(nullptr);
        target.Reset();
        images.clear();
    }
    EndPaint(window, &paint);
}
void SwitcherView::hover()
{
    POINT point{};
    GetCursorPos(&point);
    ScreenToClient(window, &point);
    int next = -1;
    for (auto [item, tile] : tiles)
        if (tile.contains(point.x * 96.f / dpi, point.y * 96.f / dpi))
            next = static_cast<int>(item);
    if (next != hovered)
    {
        hovered = next;
        InvalidateRect(window, nullptr, FALSE);
    }
}
LRESULT CALLBACK SwitcherView::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<SwitcherView *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<SwitcherView *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        self->window = handle;
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        try
        {
            return self->message(message, w, l);
        }
        catch (...)
        {
            self->dismiss();
            return 0;
        }
    return DefWindowProcW(handle, message, w, l);
}
LRESULT SwitcherView::message(UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_PAINT)
    {
        paint();
        return 0;
    }
    if (message == WM_TIMER || message == WM_MOUSEMOVE)
    {
        hover();
        return 0;
    }
    if (message == WM_LBUTTONUP)
    {
        float x = GET_X_LPARAM(l) * 96.f / dpi, y = GET_Y_LPARAM(l) * 96.f / dpi;
        for (auto [item, tile] : tiles)
            if (tile.contains(x, y))
            {
                if (Rect{tile.x + tile.w - 32, tile.y + 7, 24, 24}.contains(x, y))
                {
                    if (closeRequested)
                        closeRequested(item);
                }
                else if (selected)
                    selected(item);
                break;
            }
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}
} // namespace arcsec
