#pragma once
#include "canvas.h"
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace arcsec
{
class PerformanceView
{
  public:
    void sample(HWND video);
    void reset();
    void fixture();
    void draw(Canvas &, Rect bounds, bool connected);

  private:
    struct Sample
    {
        uint64_t at = 0;
        std::array<float, 7> median{}, tail{};
        float clientCpu = 0, hostCpu = 0, uiCpu = 0, fps = 0, rtt = 0;
        float receiveMbps = 0, sendMbps = 0;
        uint64_t retransmits = 0, expired = 0, pending = 0, receivedBytes = 0, sentBytes = 0;
        bool udp = false;
        unsigned hostSkipped = 0, clientSkipped = 0;
        bool host = false, fresh = false;
    };
    struct Series
    {
        std::wstring label;
        unsigned color;
        size_t index;
    };
    void graph(Canvas &, Rect, std::wstring_view, const std::vector<Series> &, unsigned group, float minimum);
    std::deque<Sample> history;
    ULONGLONG lastSample = 0;
    uint64_t uiAt = 0, uiTicks = 0;
    uint64_t networkAt = 0, networkReceived = 0, networkSent = 0;
};
} // namespace arcsec
