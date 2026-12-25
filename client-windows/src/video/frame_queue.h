#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>

// Absorb small decoder bursts without allowing a growing presentation backlog.
template<class T> class FrameQueue {
    struct Entry {T frame;uint64_t ready;};
    std::deque<Entry> frames;
public:
    bool empty()const{return frames.empty();}
    unsigned push(T frame,uint64_t ready){
        unsigned dropped=0;
        if(frames.size()==2){frames.pop_front();dropped=1;}
        frames.push_back({std::move(frame),ready});return dropped;
    }
    std::optional<T> take(uint64_t now,uint64_t maximumAge,unsigned& dropped){
        while(frames.size()>1&&frames.front().ready&&now>frames.front().ready&&now-frames.front().ready>maximumAge){frames.pop_front();++dropped;}
        if(frames.empty())return std::nullopt;
        auto frame=std::move(frames.front().frame);frames.pop_front();return frame;
    }
};
