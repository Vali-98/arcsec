#include "frame_presenter.h"
#include <chrono>
#include <cstdio>
#include <stdexcept>

FramePresenter::FramePresenter(Renderer& renderer,HWND window,const PlayerOptions& options,std::atomic<bool>& stopping,std::atomic<unsigned>& presented):renderer(renderer),window(window),options(options),stopping(stopping),presented(presented),thread([this]{run();}){}
FramePresenter::~FramePresenter(){{std::lock_guard lock(mutex);quit=true;}changed.notify_one();thread.join();}
void FramePresenter::submit(IMFSample* sample,unsigned width,unsigned height){std::lock_guard lock(mutex);latest.sample=sample;latest.width=width;latest.height=height;changed.notify_one();}
void FramePresenter::run(){
    bool com=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    try{
        if(!com)throw std::runtime_error("Cannot initialize video presentation");
        Frame current;unsigned formatWidth=0,formatHeight=0,count=0;RECT previous{};
        auto started=std::chrono::steady_clock::now();
        for(;;){
            Frame next;bool fresh=false;
            {std::unique_lock lock(mutex);changed.wait_for(lock,std::chrono::milliseconds(50),[&]{return quit||stopping||latest.sample;});if(quit||stopping)break;if(latest.sample){next=std::move(latest);latest={};fresh=true;}}
            RECT bounds{};GetClientRect(window,&bounds);
            if(fresh)current=std::move(next);
            else if(EqualRect(&bounds,&previous))continue;
            if(!current.sample)continue;previous=bounds;
            if(current.width!=formatWidth||current.height!=formatHeight){renderer.resetFormat();formatWidth=current.width;formatHeight=current.height;}
            auto target=options.frameLimit?static_cast<unsigned>(options.frameLimit):1u;
            auto snapshot=count+1==target?options.snapshot:std::string{};
            if(!renderer.render(current.sample.Get(),current.width,current.height,snapshot))continue;
            if(!fresh)continue;
            presented=++count;
            if(count==1||count%60==0){double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();std::printf("Rendered %u frames, %.1f fps average; latest decoded frame presentation\n",count,count/seconds);std::fflush(stdout);}
            if(options.frameLimit&&count>=static_cast<unsigned>(options.frameLimit)){stopping=true;PostMessage(window,WM_CLOSE,0,0);break;}
        }
    }catch(const std::exception& error){std::fprintf(stderr,"ERROR: %s\n",error.what());std::fflush(stderr);PostMessage(window,WM_APP+16,0,0);}
    if(com)CoUninitialize();
}
