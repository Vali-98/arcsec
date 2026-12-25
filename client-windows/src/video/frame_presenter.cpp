#include "frame_presenter.h"
#include <chrono>
#include <cstdio>
#include <stdexcept>

FramePresenter::FramePresenter(Renderer& renderer,HWND window,const PlayerOptions& options,std::atomic<bool>& stopping,std::atomic<unsigned>& presented):renderer(renderer),window(window),options(options),stopping(stopping),presented(presented),thread([this]{run();}){}
FramePresenter::~FramePresenter(){{std::lock_guard lock(mutex);quit=true;}changed.notify_one();thread.join();}
void FramePresenter::submit(IMFSample* sample,unsigned width,unsigned height,FrameTiming timing){std::lock_guard lock(mutex);Frame frame;frame.sample=sample;frame.width=width;frame.height=height;frame.timing=timing;replaced.fetch_add(pending.push(std::move(frame),timing.outputAt));changed.notify_one();}
void FramePresenter::run(){
    SetThreadDescription(GetCurrentThread(),L"Arcsec presentation");
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
    bool com=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    try{
        if(!com)throw std::runtime_error("Cannot initialize video presentation");
        Frame current;unsigned formatWidth=0,formatHeight=0,count=0;RECT previous{};
        auto started=std::chrono::steady_clock::now();
        PerformanceMonitor performance(window,options.performance);
        for(;;){
            Frame next;bool fresh=false;
            {std::unique_lock lock(mutex);changed.wait_for(lock,std::chrono::milliseconds(50),[&]{return quit||stopping||!pending.empty();});if(quit||stopping)break;}
            performance.dropped(replaced.exchange(0));performance.refresh();
            RECT bounds{};GetClientRect(window,&bounds);
            {std::lock_guard lock(mutex);if(pending.empty()&&(!current.sample||EqualRect(&bounds,&previous)))continue;}
            if(!bounds.right||!bounds.bottom||IsIconic(GetAncestor(window,GA_ROOT))){
                std::unique_lock lock(mutex);
                changed.wait_for(lock,std::chrono::milliseconds(100),[&]{return quit||stopping;});
                continue;
            }
            // Wait before choosing an image; stale bursts can still be discarded.
            // A bounded wait keeps disconnect and resize teardown responsive.
            if(!renderer.waitForFrame(20))continue;
            {std::lock_guard lock(mutex);if(quit||stopping)break;unsigned dropped=0;if(auto frame=pending.take(performanceNow(),1'000'000/options.frameRate,dropped)){next=std::move(*frame);fresh=true;}replaced.fetch_add(dropped);}
            if(fresh)current=std::move(next);
            else if(EqualRect(&bounds,&previous))continue;
            if(!current.sample)continue;previous=bounds;
            if(current.width!=formatWidth||current.height!=formatHeight){renderer.resetFormat();formatWidth=current.width;formatHeight=current.height;}
            auto target=options.frameLimit?static_cast<unsigned>(options.frameLimit):1u;
            auto snapshot=count+1==target?options.snapshot:std::string{};
            auto rendering=options.performance?performanceNow():0;
            if(!renderer.render(current.sample.Get(),current.width,current.height,snapshot))continue;
            if(!fresh)continue;
            if(options.performance)performance.record(current.timing,rendering>=current.timing.outputAt?rendering-current.timing.outputAt:0,performanceNow()-rendering);
            presented=++count;
            if(count==1||count%60==0){double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();std::printf("Rendered %u frames, %.1f fps average; latest decoded frame presentation\n",count,count/seconds);std::fflush(stdout);}
            if(options.frameLimit&&count>=static_cast<unsigned>(options.frameLimit)){stopping=true;PostMessage(window,WM_CLOSE,0,0);break;}
        }
    }catch(const std::exception& error){std::fprintf(stderr,"ERROR: %s\n",error.what());std::fflush(stderr);PostMessage(window,WM_APP+16,0,0);}
    if(com)CoUninitialize();
}
