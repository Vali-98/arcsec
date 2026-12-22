#pragma once
#include <windows.h>
#include <mutex>
#include <vector>
#include "cursor_size.h"

// Network delivery only updates the pending image. All cursor handles belong to
// the window thread, including regeneration after resize, DPI, and mode changes.
class CursorDisplay {
public:
    CursorDisplay(HWND window, CursorMode mode) : window(window), mode(mode) {}
    ~CursorDisplay() { close(); }
    void submit(const std::vector<unsigned char>& packet);
    void refresh();
    void setMode(CursorMode value) { mode = value; refresh(); }
    void setVideoSize(unsigned width, unsigned height) { videoWidth = width; videoHeight = height; refresh(); }
    void close();
private:
    HWND window;
    CursorMode mode;
    unsigned videoWidth = 1920, videoHeight = 1080;
    CursorSize size{};
    std::mutex mutex;
    bool closed = false;
    std::vector<unsigned char> pending, image;
    HCURSOR handle = nullptr;
};
