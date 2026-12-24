#pragma once
#include <windows.h>
#include <d2d1_3.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <vector>

class SvgRenderer
{
  public:
    explicit SvgRenderer(const std::filesystem::path &source);
    void png(unsigned size, const std::filesystem::path &destination);

  private:
    std::vector<BYTE> render(unsigned size, bool crop);
    Microsoft::WRL::ComPtr<ID2D1DeviceContext5> context;
    Microsoft::WRL::ComPtr<ID2D1SvgDocument> document;
    Microsoft::WRL::ComPtr<IWICImagingFactory> imaging;
    D2D1_RECT_F bounds{};
};
void checkAsset(HRESULT result, const char *message);
