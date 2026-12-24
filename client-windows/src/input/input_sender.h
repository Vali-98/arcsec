#pragma once
#include "../transport/connection.h"
#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
enum class InputKind : uint32_t { key = 1, move = 2, button = 3, scroll = 4, reset = 5, heartbeat = 6, configure = 7, bitrate = 8, ping = 9, inputProbe=10,shareTarget=11,desktopDrag=12 };
struct InputPacket {
    InputKind kind;
    uint32_t a = 0, b = 0, c = 0, d = 0;
    std::array<unsigned char, 24> bytes() const;
};
class InputSender {
public:
    InputSender(Connection&, std::function<void()> failure);
    ~InputSender();
    void post(InputPacket);
private:
    void run();
    Connection& connection;
    std::function<void()> failure;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<InputPacket> queue;
    bool stopping = false;
    std::thread thread;
};
