#pragma once
#include "renderer.h"
#include "video_player.h"
#include "frame_queue.h"
#include <wrl/client.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

// Decode every reference picture; keep at most two fresh completed images.
// Vsync must never hold up the TLS reader or cursor/status packets.
class FramePresenter {
public:
    FramePresenter(Renderer&,HWND,const PlayerOptions&,std::atomic<bool>&,std::atomic<unsigned>&);
    ~FramePresenter();
    void submit(IMFSample*,unsigned,unsigned,FrameTiming = {});
private:
    struct Frame {Microsoft::WRL::ComPtr<IMFSample> sample;unsigned width=0,height=0;FrameTiming timing;};
    void run();
    Renderer& renderer;HWND window;PlayerOptions options;
    std::atomic<bool>& stopping;std::atomic<unsigned>& presented;
    std::mutex mutex;std::condition_variable changed;FrameQueue<Frame> pending;bool quit=false;
    std::atomic<unsigned> replaced=0;
    std::thread thread;
};
