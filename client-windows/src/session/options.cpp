#include "options.h"
#include "frame_rate.h"
#include <stdexcept>
Options parseOptions(int argc,char** argv) {
    Options result;
    for(int i=1;i+1<argc;++i)if(std::string(argv[i])=="--profile")result.profilePath=argv[i+1];
    result.profile=loadProfile(result.profilePath);
    result.connection={result.profile.host,result.profile.port,result.profile.fingerprint,result.profile.token};
    result.bitrate=result.profile.bitrate; result.fullscreen=result.profile.fullscreen; result.swapCommandControl=result.profile.swap;
    result.cursorMode=static_cast<CursorMode>(result.profile.cursorMode);
    result.player.frameRate=result.profile.frameRate;
    for(int i=1;i<argc;++i) {
        std::string arg=argv[i];
        if(arg=="--profile" && i+1<argc)++i;
        else if(arg=="--probe") { result.operation=Operation::probe; result.connection.fingerprint=""; }
        else if(arg=="--pair")result.operation=Operation::pair;
        else if(arg=="--check")result.operation=Operation::check;
        else if(arg=="--headless")result.operation=Operation::headless;
        else if(arg=="--benchmark"){result.operation=Operation::stream;result.hidden=true;result.benchmark=true;result.player.performance=true;result.player.offscreen=true;}
        else if(arg=="--files") { result.operation=Operation::files; result.connection.role=1; }
        else if(arg=="--drop-probe")result.operation=Operation::dropProbe;
        else if(arg=="--frames" && i+1<argc)result.player.frameLimit=std::stoi(argv[++i]);
        else if(arg=="--seconds" && i+1<argc)result.seconds=std::stoul(argv[++i]);
        else if(arg=="--snapshot" && i+1<argc)result.player.snapshot=argv[++i];
        else if(arg=="--record" && i+1<argc)result.recording=argv[++i];
        else if(arg=="--port" && i+1<argc)result.connection.port=std::stoul(argv[++i]);
        else if(arg=="--address" && i+1<argc) { std::string host=argv[++i]; result.connection.host={host.begin(),host.end()}; }
        else if(arg=="--fingerprint" && i+1<argc)result.connection.fingerprint=argv[++i];
        else if(arg=="--swap-command-control")result.swapCommandControl=true;
        else if(arg=="--fullscreen")result.fullscreen=true;
        else if(arg=="--parent" && i+1<argc)result.parentWindow=std::stoull(argv[++i],nullptr,0);
        else if(arg=="--hidden")result.hidden=true;
        else if(arg=="--no-audio")result.noAudio=true;
        else if(arg=="--performance")result.player.performance=true;
        else if(arg=="--fps"&&i+1<argc)result.player.frameRate=std::stoul(argv[++i]);
        else if(arg=="--transport"&&i+1<argc){std::string mode=argv[++i];if(mode!="udp"&&mode!="tcp")throw std::runtime_error("Invalid transport");result.connection.datagrams=mode=="udp";}
        else if(arg=="--cursor-mode" && i+1<argc) {
            std::string mode=argv[++i];
            if(mode=="host")result.cursorMode=CursorMode::host;
            else if(mode=="client")result.cursorMode=CursorMode::client;
            else if(mode=="scaled")result.cursorMode=CursorMode::scaled;
            else throw std::runtime_error("Invalid cursor mode");
        }
        else if(arg=="--connect"){}
        else if(arg=="--width" && i+1<argc)result.width=std::stoul(argv[++i]);
        else if(arg=="--height" && i+1<argc)result.height=std::stoul(argv[++i]);
        else if(arg=="--bitrate" && i+1<argc)result.bitrate=std::stoul(argv[++i]);
        else if(arg=="--window-x" && i+1<argc)result.windowX=std::stoi(argv[++i]);
        else if(arg=="--window-y" && i+1<argc)result.windowY=std::stoi(argv[++i]);
        else throw std::runtime_error("Invalid command-line option");
    }
    if(!validHost(result.connection.host) || result.connection.port<1 || result.connection.port>65535 || result.player.frameLimit<0 || result.seconds>86400 || result.bitrate<2 || result.bitrate>100 || !validFrameRate(result.player.frameRate) ||
       ((result.width==0)!=(result.height==0)) || result.width>4096 || result.height>4096 || uint64_t(result.width)*result.height>8847360 || result.width%2 || result.height%2)throw std::runtime_error("Invalid host address or stream settings");
    return result;
}
