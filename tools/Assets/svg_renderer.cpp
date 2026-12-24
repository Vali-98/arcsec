#include "svg_renderer.h"
#include <d3d11.h>
#include <dxgi.h>
#include <shlwapi.h>
#include <fstream>
#include <string>
#include <stdexcept>
#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;
void checkAsset(HRESULT result, const char *message)
{
    if (FAILED(result))
        throw std::runtime_error(message);
}
SvgRenderer::SvgRenderer(const std::filesystem::path &source)
{
    std::ifstream input(source, std::ios::binary);
    if (!input)
        throw std::runtime_error("Cannot open SVG logo");
    std::string xml((std::istreambuf_iterator<char>(input)), {});
    // Direct2D implements SVG 1.1's namespaced use reference.
    if (xml.find("xmlns:xlink=") == std::string::npos)
    {
        auto position = xml.find("<svg");
        if (position == std::string::npos)
            throw std::runtime_error("Invalid SVG logo");
        xml.insert(position + 4, " xmlns:xlink=\"http://www.w3.org/1999/xlink\"");
    }
    size_t offset = 0;
    while ((offset = xml.find(" href=", offset)) != std::string::npos)
    {
        xml.replace(offset, 6, " xlink:href=");
        offset += 12;
    }
    ComPtr<ID3D11Device> graphics;
    checkAsset(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 nullptr, 0, D3D11_SDK_VERSION, &graphics, nullptr, nullptr),
               "Cannot initialize icon renderer");
    ComPtr<IDXGIDevice> dxgi;
    checkAsset(graphics.As(&dxgi), "Cannot initialize icon graphics");
    ComPtr<ID2D1Factory1> factory;
    checkAsset(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()),
               "Cannot initialize SVG renderer");
    ComPtr<ID2D1Device> device;
    checkAsset(factory->CreateDevice(dxgi.Get(), &device), "Cannot create SVG device");
    ComPtr<ID2D1DeviceContext> base;
    checkAsset(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &base),
               "Cannot create SVG context");
    checkAsset(base.As(&context), "Windows SVG rendering is unavailable");
    ComPtr<IStream> stream;
    stream.Attach(
        SHCreateMemStream(reinterpret_cast<const BYTE *>(xml.data()), static_cast<UINT>(xml.size())));
    if (!stream)
        throw std::runtime_error("Cannot read SVG logo");
    checkAsset(context->CreateSvgDocument(stream.Get(), D2D1::SizeF(200, 200), &document),
               "Cannot load SVG logo");
    checkAsset(
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging)),
        "Cannot initialize PNG encoder");
    auto pixels = render(1024, false);
    int left = 1024, top = 1024, right = 0, bottom = 0;
    for (int y = 0; y < 1024; ++y)
        for (int x = 0; x < 1024; ++x)
            if (pixels[(y * 1024 + x) * 4 + 3])
            {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x + 1);
                bottom = std::max(bottom, y + 1);
            }
    if (right <= left || bottom <= top)
        throw std::runtime_error("SVG logo rendered empty");
    constexpr float unit = 200.f / 1024;
    bounds = D2D1::RectF(left * unit, top * unit, right * unit, bottom * unit);
}
std::vector<BYTE> SvgRenderer::render(unsigned size, bool crop)
{
    D2D1_BITMAP_PROPERTIES1 properties{};
    properties.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    properties.dpiX = properties.dpiY = 96;
    properties.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
    ComPtr<ID2D1Bitmap1> bitmap;
    checkAsset(context->CreateBitmap(D2D1::SizeU(size, size), nullptr, 0, &properties, &bitmap),
               "Cannot create icon surface");
    context->SetTarget(bitmap.Get());
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0, 0.f));
    float scale = size / 200.f;
    auto transform = D2D1::Matrix3x2F::Scale(scale, scale);
    if (crop)
    {
        float width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        scale = std::min(size / (width + 4), size / (height + 4));
        transform = D2D1::Matrix3x2F::Scale(scale, scale) *
                    D2D1::Matrix3x2F::Translation((size - width * scale) / 2 - bounds.left * scale,
                                                  (size - height * scale) / 2 - bounds.top * scale);
    }
    context->SetTransform(transform);
    context->DrawSvgDocument(document.Get());
    checkAsset(context->EndDraw(), "Cannot render SVG logo");
    context->SetTarget(nullptr);
    properties.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    ComPtr<ID2D1Bitmap1> readable;
    checkAsset(context->CreateBitmap(D2D1::SizeU(size, size), nullptr, 0, &properties, &readable),
               "Cannot read icon surface");
    checkAsset(readable->CopyFromBitmap(nullptr, bitmap.Get(), nullptr), "Cannot copy icon surface");
    D2D1_MAPPED_RECT mapped{};
    checkAsset(readable->Map(D2D1_MAP_OPTIONS_READ, &mapped), "Cannot map icon surface");
    std::vector<BYTE> pixels(static_cast<size_t>(size) * size * 4);
    for (unsigned row = 0; row < size; ++row)
        std::memcpy(pixels.data() + row * size * 4, mapped.bits + row * mapped.pitch, size * 4);
    readable->Unmap();
    return pixels;
}
void SvgRenderer::png(unsigned size, const std::filesystem::path &destination)
{
    auto pixels = render(size, true);
    ComPtr<IWICBitmap> bitmap;
    checkAsset(imaging->CreateBitmapFromMemory(size, size, GUID_WICPixelFormat32bppPBGRA, size * 4,
                                               static_cast<UINT>(pixels.size()), pixels.data(), &bitmap),
               "Cannot encode icon pixels");
    ComPtr<IWICFormatConverter> converter;
    checkAsset(imaging->CreateFormatConverter(&converter), "Cannot convert icon pixels");
    checkAsset(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom),
               "Cannot convert icon alpha");
    ComPtr<IWICStream> stream;
    checkAsset(imaging->CreateStream(&stream), "Cannot create PNG output");
    checkAsset(stream->InitializeFromFilename(destination.c_str(), GENERIC_WRITE), "Cannot open PNG output");
    ComPtr<IWICBitmapEncoder> encoder;
    checkAsset(imaging->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder),
               "Cannot create PNG encoder");
    checkAsset(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Cannot initialize PNG encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    checkAsset(encoder->CreateNewFrame(&frame, nullptr), "Cannot create PNG frame");
    checkAsset(frame->Initialize(nullptr), "Cannot initialize PNG frame");
    checkAsset(frame->SetSize(size, size), "Cannot size PNG frame");
    auto format = GUID_WICPixelFormat32bppBGRA;
    checkAsset(frame->SetPixelFormat(&format), "Cannot set PNG pixel format");
    checkAsset(frame->WriteSource(converter.Get(), nullptr), "Cannot encode PNG frame");
    checkAsset(frame->Commit(), "Cannot finish PNG frame");
    checkAsset(encoder->Commit(), "Cannot finish PNG output");
}
