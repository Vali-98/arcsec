#include "cursor_display.h"
#include "remote_cursor.h"
#include "../window_messages.h"

namespace {
std::vector<unsigned char> resizeCursor(const std::vector<unsigned char>& source,
    unsigned width, unsigned height, unsigned targetWidth, unsigned targetHeight) {
    std::vector<unsigned char> result(20 + size_t(targetWidth) * targetHeight * 4);
    for (unsigned y = 0; y < targetHeight; ++y) {
        double sy = std::clamp((y + 0.5) * height / targetHeight - 0.5, 0.0, double(height - 1));
        unsigned y0 = unsigned(sy), y1 = (std::min)(y0 + 1, height - 1);
        double fy = sy - y0;
        for (unsigned x = 0; x < targetWidth; ++x) {
            double sx = std::clamp((x + 0.5) * width / targetWidth - 0.5, 0.0, double(width - 1));
            unsigned x0 = unsigned(sx), x1 = (std::min)(x0 + 1, width - 1);
            double fx = sx - x0;
            for (unsigned channel = 0; channel < 4; ++channel) {
                auto at = [&](unsigned px, unsigned py) { return source[20 + (size_t(py) * width + px) * 4 + channel]; };
                double top = at(x0, y0) * (1 - fx) + at(x1, y0) * fx;
                double bottom = at(x0, y1) * (1 - fx) + at(x1, y1) * fx;
                result[20 + (size_t(y) * targetWidth + x) * 4 + channel] = static_cast<unsigned char>(std::lround(top * (1 - fy) + bottom * fy));
            }
        }
    }
    return result;
}
}

void CursorDisplay::submit(const std::vector<unsigned char>& packet) {
    std::lock_guard lock(mutex);
    if (closed) return;
    pending = packet;
    PostMessage(window, Messages::cursorImage, 0, 0);
}

void CursorDisplay::refresh() {
    bool changed = false;
    {
        std::lock_guard lock(mutex);
        if (closed) return;
        if (!pending.empty()) { image = std::move(pending); pending.clear(); changed = true; }
    }
    if (image.empty()) return;
    unsigned width = 0, height = 0, x = 0, y = 0;
    if (!cursorPacket(image, width, height, x, y)) return;
    RECT bounds{}; GetClientRect(window, &bounds);
    auto systemSize = static_cast<unsigned>((std::max)(1, GetSystemMetricsForDpi(SM_CXCURSOR, GetDpiForWindow(window))));
    auto next = cursorSize(width, height, x, y, mode, videoWidth, videoHeight,
        static_cast<unsigned>(bounds.right), static_cast<unsigned>(bounds.bottom), systemSize);
    if (!changed && handle && next.width == size.width && next.height == size.height && next.x == size.x && next.y == size.y) return;
    auto resized = resizeCursor(image, width, height, next.width, next.height);
    auto replacement = createMacCursor(resized, next.width, next.height, next.x, next.y);
    SetPropW(window, L"ArcsecCursor", replacement);
    POINT point{}; GetCursorPos(&point);
    if (WindowFromPoint(point) == window && GetAncestor(window, GA_ROOT) == GetForegroundWindow()) SetCursor(replacement);
    else if (handle && GetCursor() == handle) SetCursor(LoadCursor(nullptr, IDC_ARROW));
    auto old = handle; handle = replacement; size = next;
    if (old) DestroyCursor(old);
}

void CursorDisplay::close() {
    { std::lock_guard lock(mutex); closed = true; pending.clear(); }
    RemovePropW(window, L"ArcsecCursor");
    if (handle) {
        if (GetCursor() == handle) SetCursor(LoadCursor(nullptr, IDC_ARROW));
        DestroyCursor(handle); handle = nullptr;
    }
}
