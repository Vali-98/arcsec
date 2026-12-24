#pragma once
#include "canvas.h"

namespace arcsec
{
class LatencyBadge
{
  public:
    LatencyBadge(HWND owner, HWND video);
    ~LatencyBadge();

  private:
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    void update();
    void paint();
    HWND owner = nullptr, video = nullptr, window = nullptr;
    Canvas canvas;
    ComPtr<ID2D1HwndRenderTarget> target;
    unsigned high = 0, low = 0;
    bool bad = false;
    ULONGLONG sampled = 0;
};
} // namespace arcsec
