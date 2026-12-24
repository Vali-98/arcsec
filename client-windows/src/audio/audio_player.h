#pragma once
#include <vector>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();
    void push(const std::vector<unsigned char>&,unsigned rate,unsigned frames);
private:
    struct Block {std::vector<unsigned char> bytes;unsigned rate,frames;};
    void run();
    std::mutex mutex;std::condition_variable changed;std::deque<Block> queue;
    bool stopping=false;
    std::atomic<unsigned> deviceGeneration{0};
    std::thread thread;
};
