#pragma once
#include <windows.h>
#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

inline uint64_t performanceNow()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}
struct HostFrameTiming
{
    bool valid = false;
    uint32_t capture = 0, encode = 0, packetize = 0, skipped = 0, cpu = 0;
};
bool readFrameTiming(std::span<const unsigned char>, HostFrameTiming &);
struct FrameTiming
{
    HostFrameTiming host;
    uint64_t inputAt = 0, outputAt = 0;
    uint32_t read = 0;
};
unsigned timingPercentile(std::vector<unsigned> values, unsigned percentile);

// Presenter-thread counters. Times are CPU/API observations, never GPU scanout.
class PerformanceMonitor
{
  public:
    explicit PerformanceMonitor(HWND window, bool enabled);
    void record(const FrameTiming &, uint64_t queue, uint64_t submit);
    void dropped(unsigned count = 1)
    {
        replaced += count;
    }
    void refresh();

  private:
    struct Sample
    {
        std::array<unsigned, 7> stages;
        bool host;
    };
    HWND window;
    bool enabled;
    std::vector<Sample> samples;
    uint64_t updated = 0, cpuAt = 0, cpuTicks = 0;
    unsigned frames = 0, replaced = 0, skipped = 0, hostCpu = 0;
};
