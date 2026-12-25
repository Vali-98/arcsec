#pragma once
#include "canvas.h"
#include <string>

namespace arcsec
{
class Notifications
{
  public:
    explicit Notifications(HWND owner);
    ~Notifications();
    void notice(std::wstring text, bool error = false);
    void transfer(std::wstring text, uint64_t copied, uint64_t total);
    void finish(bool success);
    void dismissTransfer();
    bool active() const
    {
        return !text.empty();
    }
    void update();

  private:
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    void paint();
    void draw(HDC dc);
    void position();
    HWND owner = nullptr, window = nullptr;
    Canvas canvas;
    ComPtr<ID2D1DCRenderTarget> target;
    std::wstring text;
    ULONGLONG until = 0, started = 0;
    bool failed = false, copying = false;
    float progress = 0;
};
} // namespace arcsec
