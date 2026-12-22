#pragma once
#include <windows.h>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
struct PlayerOptions {
    int frameLimit = 0;
    std::string snapshot;
};
class VideoPlayer {
public:
    VideoPlayer(HWND, PlayerOptions, std::atomic<bool>& stopping, std::atomic<unsigned>& frames);
    ~VideoPlayer();
    void push(const std::vector<BYTE>&);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
