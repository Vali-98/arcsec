#include "canvas.h"
#include "platform/text.h"
#include <cmath>
#include <functional>
#include <string>

namespace arcsec
{
Canvas::Canvas()
{
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()),
          "Cannot initialize drawing");
    check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                              reinterpret_cast<IUnknown **>(dwrite.GetAddressOf())),
          "Cannot initialize text");
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)),
          "Cannot initialize imaging");
}
void Canvas::bind(ID2D1RenderTarget *value)
{
    target = value;
    logoImage.Reset();
    brush.Reset();
    if (target)
        check(target->CreateSolidColorBrush(color(theme::text), brush.GetAddressOf()),
              "Cannot create drawing brush");
}
void Canvas::clear(unsigned rgb)
{
    target->Clear(color(rgb));
}
void Canvas::box(Rect rect, unsigned rgb, float radius, float alpha)
{
    brush->SetColor(color(rgb, alpha));
    if (radius > 0)
        target->FillRoundedRectangle(D2D1::RoundedRect(rect.d2d(), radius, radius), brush.Get());
    else
        target->FillRectangle(rect.d2d(), brush.Get());
}
void Canvas::outline(Rect rect, unsigned rgb, float radius, float stroke)
{
    brush->SetColor(color(rgb));
    if (radius > 0)
        target->DrawRoundedRectangle(D2D1::RoundedRect(rect.d2d(), radius, radius), brush.Get(), stroke);
    else
        target->DrawRectangle(rect.d2d(), brush.Get(), stroke);
}
void Canvas::line(float x, float y, float x2, float y2, unsigned rgb, float stroke)
{
    brush->SetColor(color(rgb));
    target->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x2, y2), brush.Get(), stroke);
}
void Canvas::text(std::wstring_view value, Rect rect, float size, unsigned rgb, bool bold,
                  DWRITE_TEXT_ALIGNMENT alignment)
{
    ComPtr<IDWriteTextFormat> format;
    check(dwrite->CreateTextFormat(L"Segoe UI", nullptr,
                                   bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &format),
          "Cannot create text format");
    format->SetTextAlignment(alignment);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    ComPtr<IDWriteTextLayout> layout;
    check(dwrite->CreateTextLayout(value.data(), static_cast<UINT32>(value.size()), format.Get(), rect.w,
                                   rect.h, &layout),
          "Cannot lay out text");
    ComPtr<IDWriteInlineObject> ellipsis;
    dwrite->CreateEllipsisTrimmingSign(format.Get(), &ellipsis);
    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    layout->SetTrimming(&trimming, ellipsis.Get());
    brush->SetColor(color(rgb));
    target->DrawTextLayout(D2D1::Point2F(rect.x, rect.y), layout.Get(), brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Canvas::icon(std::wstring_view kind, Rect r, unsigned rgb)
{
    auto x = [&](float value) { return r.x + value * r.w / 24; };
    auto y = [&](float value) { return r.y + value * r.h / 24; };
    if (kind == L"computer")
    {
        outline({x(3), y(4), r.w * 18 / 24, r.h * 13 / 24}, rgb, 2);
        line(x(12), y(17), x(12), y(21), rgb, 1.5f);
        line(x(7), y(21), x(17), y(21), rgb, 1.5f);
    }
    else if (kind == L"close")
    {
        line(x(6), y(6), x(18), y(18), rgb, 1.6f);
        line(x(18), y(6), x(6), y(18), rgb, 1.6f);
    }
    else if (kind == L"chevron")
    {
        line(x(6), y(9), x(12), y(15), rgb, 1.6f);
        line(x(12), y(15), x(18), y(9), rgb, 1.6f);
    }
    else if (kind == L"folder")
    {
        outline({x(2), y(7), r.w * 20 / 24, r.h * 13 / 24}, rgb, 2);
        line(x(3), y(7), x(3), y(4), rgb);
        line(x(3), y(4), x(10), y(4), rgb);
        line(x(10), y(4), x(13), y(7), rgb);
    }
    else if (kind == L"file")
    {
        outline({x(5), y(2), r.w * 14 / 24, r.h * 20 / 24}, rgb, 2);
        line(x(9), y(9), x(15), y(9), rgb);
        line(x(9), y(13), x(15), y(13), rgb);
    }
    else if (kind == L"wifi")
    {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        check(d2d->CreatePathGeometry(&path), "Cannot draw network icon");
        check(path->Open(&sink), "Cannot draw network icon");
        for (int i = 0; i < 3; ++i)
        {
            float offset = i * 3.f;
            sink->BeginFigure(D2D1::Point2F(x(3 + offset), y(8 + offset)), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x(8), y(3 + offset * 1.5f)),
                                                D2D1::Point2F(x(16), y(3 + offset * 1.5f)),
                                                D2D1::Point2F(x(21 - offset), y(8 + offset))));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        sink->Close();
        brush->SetColor(color(rgb));
        target->DrawGeometry(path.Get(), brush.Get(), 2.4f);
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x(12), y(19)), r.w * .06f, r.h * .06f), brush.Get());
    }
    else if (kind == L"refresh")
    {
        brush->SetColor(color(rgb));
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x(12), y(12)), r.w * .31f, r.h * .31f), brush.Get(),
                            1.5f);
        line(x(18), y(4), x(19), y(11), rgb, 1.5f);
        line(x(19), y(11), x(13), y(10), rgb, 1.5f);
    }
    else if (kind == L"up" || kind == L"download" || kind == L"upload")
    {
        bool down = kind == L"download";
        float head = down ? 17.f : 7.f, tail = down ? 7.f : 17.f;
        line(x(12), y(head), x(12), y(tail), rgb, 1.5f);
        line(x(7), y(12), x(12), y(head), rgb, 1.5f);
        line(x(12), y(head), x(17), y(12), rgb, 1.5f);
    }
    else if (kind == L"performance")
    {
        line(x(3),y(19),x(21),y(19),rgb,1.5f);
        line(x(3),y(19),x(3),y(4),rgb,1.5f);
        line(x(5),y(15),x(10),y(10),rgb,2);
        line(x(10),y(10),x(14),y(13),rgb,2);
        line(x(14),y(13),x(21),y(5),rgb,2);
    }
    else if (kind == L"settings")
    {
        brush->SetColor(color(rgb));
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x(12), y(12)), r.w * .29f, r.h * .29f), brush.Get(),
                            1.5f);
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x(12), y(12)), r.w * .1f, r.h * .1f), brush.Get(),
                            1.5f);
        for (int i = 0; i < 8; i++)
        {
            float a = static_cast<float>(i) * 3.14159265f / 4;
            line(x(12 + 7 * std::cos(a)), y(12 + 7 * std::sin(a)), x(12 + 10 * std::cos(a)),
                 y(12 + 10 * std::sin(a)), rgb, 2);
        }
    }
}
void Canvas::logo(Rect rect)
{
    if (!logoImage)
    {
        HICON icon = static_cast<HICON>(
            LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101), IMAGE_ICON, 128, 128, 0));
        if (icon)
        {
            ComPtr<IWICBitmap> bitmap;
            auto result = wic->CreateBitmapFromHICON(icon, &bitmap);
            DestroyIcon(icon);
            check(result, "Cannot load Arcsec icon");
            ComPtr<IWICFormatConverter> converter;
            check(wic->CreateFormatConverter(&converter), "Cannot convert Arcsec icon");
            check(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                        nullptr, 0, WICBitmapPaletteTypeCustom),
                  "Cannot convert Arcsec icon");
            check(target->CreateBitmapFromWicBitmap(converter.Get(), &logoImage), "Cannot draw Arcsec icon");
        }
    }
    if (logoImage)
        target->DrawBitmap(logoImage.Get(), rect.d2d());
}
void Canvas::pushClip(Rect rect){target->PushAxisAlignedClip(rect.d2d(),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);}
void Canvas::popClip(){target->PopAxisAlignedClip();}
void Canvas::image(ID2D1Bitmap *bitmap, Rect rect)
{
    if (bitmap)
        target->DrawBitmap(bitmap, rect.d2d(), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}
void Canvas::snapshot(const std::wstring &path, unsigned width, unsigned height,
                      const std::function<void(Canvas &)> &draw)
{
    ComPtr<IWICBitmap> image;
    check(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &image),
          "Cannot create snapshot");
    ComPtr<ID2D1RenderTarget> rendering;
    check(d2d->CreateWicBitmapRenderTarget(image.Get(), D2D1::RenderTargetProperties(), &rendering),
          "Cannot create snapshot target");
    bind(rendering.Get());
    rendering->BeginDraw();
    draw(*this);
    check(rendering->EndDraw(), "Cannot draw snapshot");
    ComPtr<IWICStream> stream;
    check(wic->CreateStream(&stream), "Cannot create image stream");
    check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "Cannot open snapshot");
    ComPtr<IWICBitmapEncoder> encoder;
    check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "Cannot create image encoder");
    check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Cannot initialize image encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> properties;
    encoder->CreateNewFrame(&frame, &properties);
    frame->Initialize(properties.Get());
    frame->SetSize(width, height);
    auto format = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&format);
    check(frame->WriteSource(image.Get(), nullptr), "Cannot encode snapshot");
    frame->Commit();
    encoder->Commit();
    bind(nullptr);
}
} // namespace arcsec
