#pragma once
#include "../video/video_player.h"
#include "../transport/connection.h"
#include "../ui/profile.h"
#include "../input/cursor_size.h"
enum class Operation { stream,probe,pair,check,headless,files,dropProbe };
struct Options {
    Operation operation=Operation::stream;
    unsigned seconds=0,width=0,height=0,bitrate=12;
    int windowX=CW_USEDEFAULT,windowY=CW_USEDEFAULT;
    bool swapCommandControl=false,fullscreen=false;
    uintptr_t parentWindow=0;
    bool hidden=false,noAudio=false,benchmark=false;
    CursorMode cursorMode=CursorMode::client;
    PlayerOptions player;
    std::string recording;
    std::filesystem::path profilePath;
    Profile profile;
    ConnectionOptions connection;
};
Options parseOptions(int argc,char** argv);
int runUtility(Options);
int runFilesProxy(const Options&);
