#pragma once
#include <d2d1.h>
#include <dwrite.h>
#include <functional>
#include <string_view>
#include <wincodec.h>
#include <wrl/client.h>

namespace arcsec
{
using Microsoft::WRL::ComPtr;
struct Rect
{
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const
    {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    D2D1_RECT_F d2d() const
    {
        return D2D1::RectF(x, y, x + w, y + h);
    }
};
inline D2D1_COLOR_F color(unsigned rgb, float alpha = 1)
{
    return D2D1::ColorF(rgb, alpha);
}
namespace theme
{
constexpr unsigned background = 0x15171b, rail = 0x101215, surface = 0x1d2127, list = 0x101317,
                   border = 0x303640, text = 0xedf1f7, muted = 0x98a5b6, button = 0x303640, hover = 0x3c4551,
                   accent = 0x8ec5ff;
}
class Canvas
{
  public:
    Canvas();
    void bind(ID2D1RenderTarget *target);
    ID2D1Factory *factory() const
    {
        return d2d.Get();
    }
    void clear(unsigned rgb);
    void pushClip(Rect rect);
    void popClip();
    void box(Rect rect, unsigned rgb, float radius = 0, float alpha = 1);
    void outline(Rect rect, unsigned rgb, float radius = 0, float stroke = 1);
    void line(float x, float y, float x2, float y2, unsigned rgb, float stroke = 1);
    void text(std::wstring_view value, Rect rect, float size = 14, unsigned rgb = theme::text,
              bool bold = false, DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);
    void icon(std::wstring_view kind, Rect rect, unsigned rgb = theme::muted);
    void logo(Rect rect);
    void image(ID2D1Bitmap *bitmap, Rect rect);
    void snapshot(const std::wstring &path, unsigned width, unsigned height,
                  const std::function<void(Canvas &)> &draw);

  private:
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> logoImage;
};
} // namespace arcsec
