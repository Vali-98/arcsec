#include "performance_view.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <vector>

namespace arcsec
{
namespace
{
std::wstring number(float value, int digits = 1)
{
    wchar_t text[48]{};
    swprintf_s(text, L"%.*f", digits, value);
    return text;
}
} // namespace
void PerformanceView::reset()
{
    history.clear();
    lastSample = 0;
    uiAt = uiTicks = 0;
    networkAt = networkReceived = networkSent = 0;
}
void PerformanceView::sample(HWND video)
{
    if (!IsWindow(video))
        return;
    auto get = [&](const wchar_t *key) {
        return static_cast<uint64_t>(reinterpret_cast<ULONG_PTR>(GetPropW(video, key)));
    };
    auto at = get(L"ArcsecPerfAt");
    if (!at || at == lastSample)
        return;
    lastSample = at;
    Sample value;
    value.at = at;
    FILETIME created{}, exited{}, kernel{}, user{};
    auto now = GetTickCount64();
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
    {
        auto ticks = ((uint64_t(kernel.dwHighDateTime) << 32) | kernel.dwLowDateTime) +
                     ((uint64_t(user.dwHighDateTime) << 32) | user.dwLowDateTime);
        if (uiAt && now > uiAt)
            value.uiCpu = static_cast<float>(ticks - uiTicks) / static_cast<float>((now - uiAt) * 100);
        uiAt = now;
        uiTicks = ticks;
    }
    constexpr const wchar_t *keys[7][2] = {
        {L"ArcsecCapture50", L"ArcsecCapture95"}, {L"ArcsecEncode50", L"ArcsecEncode95"},
        {L"ArcsecPack50", L"ArcsecPack95"},       {L"ArcsecDecode50", L"ArcsecDecode95"},
        {L"ArcsecQueue50", L"ArcsecQueue95"},     {L"ArcsecSubmit50", L"ArcsecSubmit95"},
        {L"ArcsecRead50", L"ArcsecRead95"}};
    for (size_t i = 0; i < 7; ++i)
    {
        value.median[i] = get(keys[i][0]) / 1000.f;
        value.tail[i] = get(keys[i][1]) / 1000.f;
    }
    value.clientCpu = get(L"ArcsecClientCpu") / 10.f;
    value.hostCpu = get(L"ArcsecHostCpu") / 10.f;
    value.fps = get(L"ArcsecPerfFps") / 1000.f;
    value.rtt = static_cast<float>(get(L"ArcsecRTT"));
    value.udp = get(L"ArcsecUDP") != 0;
    value.receivedBytes = get(L"ArcsecUdpReceived");
    value.sentBytes = get(L"ArcsecUdpSent");
    auto networkTime = get(L"ArcsecUdpReportAt");
    if (networkAt && networkTime > networkAt && value.receivedBytes >= networkReceived &&
        value.sentBytes >= networkSent)
    {
        value.receiveMbps = static_cast<float>(value.receivedBytes - networkReceived) * .008f /
                            static_cast<float>(networkTime - networkAt);
        value.sendMbps = static_cast<float>(value.sentBytes - networkSent) * .008f /
                         static_cast<float>(networkTime - networkAt);
    }
    networkAt = networkTime;
    networkReceived = value.receivedBytes;
    networkSent = value.sentBytes;
    value.retransmits = get(L"ArcsecUdpRetransmits");
    value.expired = get(L"ArcsecUdpExpired");
    value.pending = get(L"ArcsecUdpPending");
    value.hostSkipped = static_cast<unsigned>(get(L"ArcsecHostSkipped"));
    value.clientSkipped = static_cast<unsigned>(get(L"ArcsecClientSkipped"));
    value.host = get(L"ArcsecHostTiming") != 0;
    auto frameAt = get(L"ArcsecPerfFrameAt");
    value.fresh = frameAt && GetTickCount64() - frameAt < 2500;
    history.push_back(value);
    while (!history.empty() && at - history.front().at > 60'000)
        history.pop_front();
}
void PerformanceView::fixture()
{
    reset();
    for (unsigned i = 0; i < 60; ++i)
    {
        Sample value;
        value.at = 1000 + uint64_t(i) * 1000;
        value.host = value.fresh = true;
        for (unsigned j = 0; j < 7; ++j)
        {
            value.median[j] = .4f + j * .45f + std::sin(i * .22f + j) * .25f;
            value.tail[j] = value.median[j] * 1.7f;
        }
        value.clientCpu = 7 + std::sin(i * .2f) * 2;
        value.uiCpu = 1 + std::sin(i * .13f) * .2f;
        value.hostCpu = 12 + std::cos(i * .17f) * 3;
        value.fps = 59.8f;
        value.udp = true;
        value.receiveMbps = 12 + std::sin(i * .13f);
        value.sendMbps = .06f;
        value.rtt = 8;
        history.push_back(value);
    }
}
void PerformanceView::graph(Canvas &c, Rect r, std::wstring_view title, const std::vector<Series> &series,
                            unsigned group, float minimum)
{
    c.box(r, theme::surface, 10);
    c.text(title, {r.x + 18, r.y + 10, r.w - 36, 26}, 15, theme::text, true);
    auto value = [&](const Sample &sample, size_t index) {
        if (group == 0)
            return sample.median[index];
        if (group == 1)
            return index == 0 ? sample.hostCpu : index == 1 ? sample.clientCpu : sample.uiCpu;
        if (group == 2)
            return index == 0 ? sample.fps : sample.rtt;
        return index == 0 ? sample.receiveMbps : sample.sendMbps;
    };
    auto valid = [&](const Sample &sample, size_t index) {
        return (group == 1 ? index != 0 || (sample.host && sample.fresh)
                           : group != 0 || index >= 3 || sample.host) &&
               (group != 0 || sample.fresh);
    };
    float maximum = minimum;
    for (const auto &sample : history)
        for (const auto &line : series)
            if (valid(sample, line.index))
                maximum = std::max(maximum, value(sample, line.index) * 1.2f);
    maximum = std::ceil(maximum / 5) * 5;
    Rect plot{r.x + 44, r.y + 46, r.w - 62, r.h - 90};
    for (unsigned i = 0; i <= 2; ++i)
    {
        float y = plot.y + plot.h * i / 2;
        c.line(plot.x, y, plot.x + plot.w, y, theme::border);
        c.text(number(maximum * (2 - i) / 2, 0), {r.x + 6, y - 9, 31, 18}, 10, theme::muted, false,
               DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    for (const auto &line : series)
    {
        for (size_t i = 1; i < history.size(); ++i)
        {
            if (!valid(history[i - 1], line.index) || !valid(history[i], line.index) ||
                history[i].at - history[i - 1].at > 2500)
                continue;
            auto point = [&](size_t n) {
                return D2D1::Point2F(
                    plot.x +
                        plot.w * (1.f - static_cast<float>(history.back().at - history[n].at) / 60'000.f),
                    plot.y + plot.h * (1 - std::clamp(value(history[n], line.index) / maximum, 0.f, 1.f)));
            };
            auto a = point(i - 1), b = point(i);
            c.line(a.x, a.y, b.x, b.y, line.color, 1.8f);
        }
    }
    float x = r.x + 18;
    for (const auto &line : series)
    {
        c.line(x, r.y + r.h - 20, x + 12, r.y + r.h - 20, line.color, 2);
        c.text(line.label, {x + 18, r.y + r.h - 31, 110, 23}, 11, theme::muted);
        x += r.w / series.size();
    }
}
void PerformanceView::draw(Canvas &c, Rect bounds, bool connected)
{
    float x = bounds.x, y = bounds.y, w = bounds.w;
    c.text(L"Last 60 seconds. Timing graphs show rolling medians.", {x, y, w, 24}, 12, theme::muted);
    y += 29;
    if (!connected)
        c.text(L"Connect to collect timings.", {x, y, w, 25}, 14);
    else if (history.empty())
        c.text(L"Waiting for timings.", {x, y, w, 25}, 14);
    else
    {
        const auto &last = history.back();
        c.text(number(last.fps) + L" FPS     RTT " + number(last.rtt, 0) + L" ms     Skipped captures " +
                   std::to_wstring(last.hostSkipped) + L"     Replaced presentations " +
                   std::to_wstring(last.clientSkipped),
               {x, y, w, 26}, 13);
        if (!last.fresh)
            c.text(L"No recent frames", {x, y + 25, w, 22}, 12, theme::muted);
    }
    y += 52;
    float gap = 16, half = (w - gap) / 2;
    graph(c, {x, y, half, 186}, L"Host · ms",
          {{L"Capture age", 0x8ec5ff, 0}, {L"Encode", 0xc7a3ff, 1}, {L"Packetize", 0xe2bc7b, 2}}, 0, 10);
    graph(c, {x + half + gap, y, half, 186}, L"Client · ms",
          {{L"Decode", 0x8ec5ff, 3}, {L"Queue", 0xe2bc7b, 4}, {L"Submit", 0x8dd3b0, 5}}, 0, 10);
    y += 202;
    graph(c, {x, y, half, 186}, L"CPU · % of one logical core",
          {{L"Mac host", 0xc7a3ff, 0}, {L"Stream worker", 0x8dd3b0, 1}, {L"Windows UI", 0xe2bc7b, 2}}, 1, 25);
    bool udp = !history.empty() && history.back().udp;
    if (udp)
        graph(c, {x + half + gap, y, half, 186}, L"UDP · Mbps",
              {{L"Receive", 0x8ec5ff, 0}, {L"Send", 0xe2bc7b, 1}}, 3, 15);
    else
        graph(c, {x + half + gap, y, half, 186}, L"Presented frames / second", {{L"FPS", 0x8ec5ff, 0}}, 2,
              90);
    y += 202;
    if (!history.empty())
    {
        const auto &last = history.back();
        constexpr const wchar_t *names[] = {L"Capture age",        L"Encode",
                                            L"Packetize",          L"Decoder output",
                                            L"Presentation queue", L"Render / Present call",
                                            L"Read / reassembly"};
        c.text(L"Stage", {x, y, half, 22}, 12, theme::muted);
        c.text(L"p50 / p95 · ms", {x + half, y, half, 22}, 12, theme::muted);
        y += 25;
        for (size_t i = 0; i < 7; ++i)
        {
            c.text(names[i], {x, y, half, 22}, 12);
            c.text(i < 3 && !last.host ? L"Unavailable"
                                       : number(last.median[i]) + L" / " + number(last.tail[i]),
                   {x + half, y, half, 22}, 12);
            y += 23;
        }
    }
    if (udp)
    {
        const auto &last = history.back();
        c.text(L"UDP retransmissions " + std::to_wstring(last.retransmits) + L"    Expired media " +
                   std::to_wstring(last.expired) + L"    Queued " + std::to_wstring(last.pending / 1024) +
                   L" KB",
               {x, y + 5, w, 25}, 11, theme::muted);
        y += 28;
        c.text(L"Received " + number(static_cast<float>(last.receivedBytes) / 1'000'000) + L" MB    Sent " +
                   number(static_cast<float>(last.sentBytes) / 1'000'000) + L" MB",
               {x, y + 5, w, 25}, 11, theme::muted);
        y += 28;
    }
    c.text(
        L"Decoder/output and submission are API timings. GPU execution and display scanout are not measured.",
        {x, y + 7, w, 30}, 11, theme::muted);
    c.text(L"Read/reassembly is not one-way latency. UDP RTT is measured from acknowledged packets.",
           {x, y + 33, w, 30}, 11, theme::muted);
}
} // namespace arcsec
