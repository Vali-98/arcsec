#include "performance.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>

bool readFrameTiming(std::span<const unsigned char> bytes, HostFrameTiming &result)
{
    if (bytes.size() < 4 || bytes[0] != 'A' || bytes[1] != 'R' || bytes[2] != 'C' || bytes[3] != 'P')
        return false;
    auto word = [&](size_t offset) {
        uint32_t value = 0;
        for (size_t i = 0; i < 4; ++i)
            value = value * 256 + bytes[offset + i];
        return value;
    };
    if (bytes.size() != 32 || word(4) != 1 || word(28) != 0)
        throw std::runtime_error("Invalid frame timing packet");
    result = {true, word(8), word(12), word(16), word(20), word(24)};
    return true;
}
unsigned timingPercentile(std::vector<unsigned> values, unsigned percentile)
{
    if (values.empty())
        return 0;
    std::sort(values.begin(), values.end());
    size_t rank = (values.size() * std::min(percentile, 100u) + 99) / 100;
    return values[std::max(size_t(1), rank) - 1];
}
namespace
{
uint64_t processTicks()
{
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0;
    auto value = [](FILETIME time) { return (uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime; };
    return value(kernel) + value(user);
}
void property(HWND window, const wchar_t *name, uint64_t value)
{
    SetPropW(window, name, reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(value)));
}
} // namespace
PerformanceMonitor::PerformanceMonitor(HWND value, bool active) : window(value), enabled(active)
{
    cpuAt = updated = performanceNow();
    cpuTicks = processTicks();
    samples.reserve(240);
}
void PerformanceMonitor::record(const FrameTiming &timing, uint64_t queue, uint64_t submit)
{
    if (!enabled)
        return;
    if (samples.size() == 240)
        samples.erase(samples.begin());
    auto bounded = [](uint64_t value) {
        return static_cast<unsigned>(std::min(value, uint64_t(UINT32_MAX)));
    };
    samples.push_back({{timing.host.capture, timing.host.encode, timing.host.packetize,
                        bounded(timing.outputAt >= timing.inputAt ? timing.outputAt - timing.inputAt : 0),
                        bounded(queue), bounded(submit), timing.read},
                       timing.host.valid});
    if (timing.host.valid)
    {
        skipped = timing.host.skipped;
        hostCpu = timing.host.cpu;
    }
    ++frames;
    refresh();
}
void PerformanceMonitor::refresh()
{
    if (!enabled)
        return;
    auto now = performanceNow();
    if (now - updated < 1'000'000)
        return;
    constexpr const wchar_t *names[7][2] = {
        {L"ArcsecCapture50", L"ArcsecCapture95"}, {L"ArcsecEncode50", L"ArcsecEncode95"},
        {L"ArcsecPack50", L"ArcsecPack95"},       {L"ArcsecDecode50", L"ArcsecDecode95"},
        {L"ArcsecQueue50", L"ArcsecQueue95"},     {L"ArcsecSubmit50", L"ArcsecSubmit95"},
        {L"ArcsecRead50", L"ArcsecRead95"}};
    std::array<std::array<unsigned,2>,7> quantiles{};
    for (size_t stage = 0; stage < 7; ++stage)
    {
        std::vector<unsigned> values;
        values.reserve(samples.size());
        for (const auto &sample : samples)
            if (stage >= 3 || sample.host)
                values.push_back(sample.stages[stage]);
        quantiles[stage]={timingPercentile(values,50),timingPercentile(values,95)};
        property(window, names[stage][0], quantiles[stage][0]);
        property(window, names[stage][1], quantiles[stage][1]);
    }
    auto ticks = processTicks();
    // CPU in tenths of one logical core's capacity; 1000 means 100% of one core.
    property(window, L"ArcsecClientCpu", (ticks - cpuTicks) * 100 / (now - cpuAt));
    property(window, L"ArcsecHostCpu", hostCpu);
    property(window, L"ArcsecPerfFps", uint64_t(frames) * 1'000'000'000 / (now - updated));
    property(window, L"ArcsecHostSkipped", skipped);
    property(window, L"ArcsecClientSkipped", replaced);
    property(window, L"ArcsecHostTiming", !samples.empty() && samples.back().host);
    if (frames)
        property(window, L"ArcsecPerfFrameAt", GetTickCount64());
    property(window, L"ArcsecPerfAt", GetTickCount64());
    std::printf(
        "PERFORMANCE fps=%.1f client_cpu=%.1f%% host_cpu=%.1f%% host_skipped=%u presentation_skipped=%u\n",
        frames * 1'000'000.0 / (now - updated), (ticks - cpuTicks) * 10.0 / (now - cpuAt), hostCpu / 10.0,
        skipped, replaced);
    std::fflush(stdout);
    constexpr const char* stages[]={"capture","encode","packetize","decode","queue","submit","read"};
    std::printf("PIPELINE");
    for(size_t i=0;i<7;++i)std::printf(" %s_p50_us=%u %s_p95_us=%u",stages[i],quantiles[i][0],stages[i],quantiles[i][1]);
    std::printf("\n");std::fflush(stdout);
    frames = 0;
    updated = cpuAt = now;
    cpuTicks = ticks;
}
