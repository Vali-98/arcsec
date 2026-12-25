#pragma once
#include "canvas.h"
#include <functional>
#include <span>

namespace arcsec
{
class StreamView
{
  public:
    struct Events
    {
        std::function<void()> toggleMenu, disconnect, positionChanged;
        std::function<bool(std::span<const std::byte>)> drop;
    };
    explicit StreamView(Events events);
    ~StreamView();
    HWND create(HWND video, double x, double y, bool fullscreen, bool visible = true,
                HWND placementAnchor = nullptr);
    void close();
    void toggleFullscreen();
    void menuOpen(bool open);
    void focus();
    void positionMenu(HWND menu);
    HWND handle() const
    {
        return window;
    }
    std::pair<double, double> position() const
    {
        return {x, y};
    }

  private:
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    LRESULT message(HWND, UINT, WPARAM, LPARAM);
    void layout();
    void paintButton();
    void opacity();
    Events events;
    Canvas canvas;
    ComPtr<ID2D1HwndRenderTarget> target;
    HWND window = nullptr, button = nullptr, video = nullptr;
    double x = .92, y = .04, startX = 0, startY = 0;
    bool fullscreen = false, menu = false, hover = false, dragging = false;
    bool showing = true;
    POINT press{};
    RECT saved{};
    DWORD savedStyle = 0;
};
} // namespace arcsec
