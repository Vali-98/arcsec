#pragma once
#include "canvas.h"
#include "services/window_catalog.h"
#include <dwmapi.h>
#include <map>

namespace arcsec
{
class SwitcherView
{
  public:
    std::function<void(size_t)> selected, closeRequested;
    SwitcherView();
    ~SwitcherView();
    void present(const std::vector<SwitchWindow> &entries, size_t index, bool list);
    void preview(unsigned id, std::string_view base64);
    void dismiss();

  private:
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    LRESULT message(UINT, WPARAM, LPARAM);
    void layout();
    void paint();
    void hover();
    void clearThumbnails();
    HWND window = nullptr;
    Canvas canvas;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IWICImagingFactory> imaging;
    std::vector<SwitchWindow> entries;
    std::vector<std::pair<size_t, Rect>> tiles;
    std::map<unsigned, std::vector<std::byte>> previews;
    std::map<unsigned, ComPtr<ID2D1Bitmap>> images;
    std::vector<HTHUMBNAIL> thumbnails;
    size_t index = 0;
    int hovered = -1;
    bool list = false;
    UINT dpi = 96;
    float width = 0, height = 0;
};
} // namespace arcsec
