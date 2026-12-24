#include "input_sender.h"
#include "input_clock.h"
#include <chrono>
std::array<unsigned char, 24> InputPacket::bytes() const {
    std::array<unsigned char, 24> data{};
    const uint32_t words[] = {0x41524349, static_cast<uint32_t>(kind), a, b, c, d};
    for (int i = 0; i < 6; ++i) for (int j = 0; j < 4; ++j) data[i * 4 + j] = static_cast<unsigned char>(words[i] >> (24 - j * 8));
    return data;
}
InputSender::InputSender(Connection& value, std::function<void()> onFailure) : connection(value), failure(std::move(onFailure)), thread(&InputSender::run, this) {}
InputSender::~InputSender() {
    { std::lock_guard lock(mutex); stopping = true; }
    changed.notify_all(); thread.join();
}
void InputSender::post(InputPacket packet) {
    bool overflow = false;
    {
        std::lock_guard lock(mutex);
        if (stopping) return;
        if (packet.kind == InputKind::move && !queue.empty() && queue.back().kind == InputKind::move) queue.back() = packet;
        else if(packet.kind==InputKind::desktopDrag && packet.c==0 && !queue.empty() && queue.back().kind==InputKind::desktopDrag && queue.back().c==0 && queue.back().d==packet.d)queue.back()=packet;
        else if (queue.size() < 256) queue.push_back(packet);
        else { overflow = true; stopping = true; }
    }
    changed.notify_one();
    if (overflow) { connection.shutdown(); failure(); }
}
void InputSender::run() {
    SetThreadDescription(GetCurrentThread(),L"Arcsec input");
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
    DWORD lastPing=GetTickCount();
    for (;;) {
        auto now=GetTickCount();
        if(now-lastPing>=1000) {
            if(!connection.sendBytes(InputPacket{InputKind::ping,inputClockMicroseconds()}.bytes()) || !connection.sendBytes(InputPacket{InputKind::inputProbe,inputClockMicroseconds()}.bytes())) { failure(); return; }
            lastPing=now;
        }
        InputPacket packet{InputKind::heartbeat};
        {
            std::unique_lock lock(mutex);
            // Keep an active session's Wi-Fi path awake even on a static desktop.
            // Real input still wakes this thread immediately; it is never polled.
            changed.wait_for(lock, std::chrono::milliseconds(20), [&] { return stopping || !queue.empty(); });
            if (stopping) return;
            if (!queue.empty()) { packet = queue.front(); queue.pop_front(); }
        }
        if (!connection.sendBytes(packet.bytes())) { failure(); return; }
    }
}
