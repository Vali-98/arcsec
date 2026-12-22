#include <windows.h>
#include <cstdio>
#include <stdexcept>
#include "../src/input/cursor_display.h"

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void check(HWND window, unsigned width, unsigned height, unsigned x, unsigned y) {
    auto cursor = static_cast<HCURSOR>(GetPropW(window, L"ArcsecCursor"));
    require(cursor != nullptr, "Missing native cursor handle");
    ICONINFO info{};
    require(GetIconInfo(cursor, &info) != FALSE, "Cannot inspect native cursor");
    BITMAP bitmap{}; GetObject(info.hbmColor, sizeof(bitmap), &bitmap);
    bool valid = bitmap.bmWidth == static_cast<LONG>(width) && bitmap.bmHeight == static_cast<LONG>(height)
        && info.xHotspot == x && info.yHotspot == y;
    DeleteObject(info.hbmColor); DeleteObject(info.hbmMask);
    require(valid, "Native cursor bitmap/hotspot does not match the requested scale");
}
}

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // Never shown, focused, or given desktop input. The cursor remains unchanged.
    auto window = CreateWindowExW(0, L"STATIC", L"Arcsec cursor check", WS_POPUP,
        0, 0, 960, 540, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!window) return 1;
    int result = 0;
    try {
        std::vector<unsigned char> packet(20 + 32 * 24 * 4, 255);
        unsigned words[] = {0x41524343, 32, 24, 8, 6};
        for (unsigned i = 0; i < 5; ++i) for (unsigned j = 0; j < 4; ++j)
            packet[i * 4 + j] = static_cast<unsigned char>(words[i] >> (24 - j * 8));
        CursorDisplay display(window, CursorMode::host);
        display.submit(packet); display.refresh(); check(window, 32, 24, 8, 6);
        display.setVideoSize(1920, 1080); display.setMode(CursorMode::scaled);
        check(window, 16, 12, 4, 3);
        SetWindowPos(window, nullptr, 0, 0, 3840, 2160, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        display.refresh(); check(window, 64, 48, 16, 12);
        display.setMode(CursorMode::client);
        auto system = static_cast<unsigned>(GetSystemMetricsForDpi(SM_CXCURSOR, GetDpiForWindow(window)));
        auto size = cursorSize(32, 24, 8, 6, CursorMode::client, 1920, 1080, 3840, 2160, system);
        check(window, size.width, size.height, size.x, size.y);
        display.setMode(CursorMode::host); check(window, 32, 24, 8, 6);
        packet[15] = 12; display.submit(packet); display.refresh(); check(window, 32, 24, 12, 6);
        display.close(); require(GetPropW(window, L"ArcsecCursor") == nullptr, "Cursor handle was not released");
        std::puts("PASS: native cursor modes, resize, hotspot updates, and cleanup");
    } catch (const std::exception& error) { std::fprintf(stderr, "FAIL: %s\n", error.what()); result = 1; }
    DestroyWindow(window); return result;
}
