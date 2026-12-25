#pragma once
#include <windows.h>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "performance.h"
struct PlayerOptions {
    int frameLimit = 0;
    std::string snapshot;
    bool performance = false;
    bool offscreen = false;
    unsigned frameRate = 90;
};
class VideoPlayer {
public:
    VideoPlayer(HWND, PlayerOptions, std::atomic<bool>& stopping, std::atomic<unsigned>& frames);
    ~VideoPlayer();
    void push(const std::vector<BYTE>&, FrameTiming timing = {});
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
