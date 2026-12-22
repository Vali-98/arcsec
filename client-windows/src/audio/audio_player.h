#pragma once
#include <vector>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();
    void push(const std::vector<unsigned char>&,unsigned rate,unsigned frames);
private:
    struct Block {std::vector<unsigned char> bytes;unsigned rate,frames;};
    void run();
    std::mutex mutex;std::condition_variable changed;std::deque<Block> queue;
    bool stopping=false;std::thread thread;
};
