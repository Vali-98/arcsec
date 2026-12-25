#include "options.h"
#include "../input/input_sender.h"
#include "../transport/host_status.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include "../audio/audio_packet.h"
#include "../input/remote_cursor.h"
#include "../input/input_clock.h"
int runUtility(Options options) {
    if(options.operation==Operation::files)return runFilesProxy(options);
    if(options.operation==Operation::pair) {
        std::getline(std::cin,options.connection.pairingCode);
        auto& code=options.connection.pairingCode; if(!code.empty() && code.back()=='\r')code.pop_back();
        if(code.size()!=8 || !std::all_of(code.begin(),code.end(),[](char c){return c>='0'&&c<='9';}))throw std::runtime_error("Enter the 8-digit code shown on the Mac");
        options.connection.token=newDeviceToken();
    }
    Connection channel(options.connection);
    if(options.operation==Operation::pair) {
        options.profile.host=options.connection.host; options.profile.port=options.connection.port;
        options.profile.token=options.connection.token; options.profile.fingerprint=options.connection.fingerprint; options.profile.paired=true;
        saveProfile(options.profile,options.profilePath); std::puts("Paired"); return 0;
    }
    if(options.operation!=Operation::headless) { std::puts("Host available"); return 0; }
    unsigned frames=0,audioBlocks=0,cursors=0; std::vector<DWORD> pings,inputDelays;
    auto started=std::chrono::steady_clock::now();
    InputSender sender(channel,[&]{channel.shutdown();});
    sender.post({InputKind::configure,options.width,options.height,options.bitrate,(options.width?1u:0u)|(options.player.performance&&channel.performanceSupported()?2u:0u)});
    std::vector<unsigned char> packet;
    while(channel.receiveVideo(packet)) {
        HostFrameTiming timing;if(readFrameTiming(packet,timing))continue;
        unsigned rate=0,audioFrames=0;
        unsigned cw=0,ch=0,cx=0,cy=0;
        if(cursorPacket(packet,cw,ch,cx,cy)){++cursors;}
        else if(audioPacket(packet,rate,audioFrames)){++audioBlocks;}
        else {
        HostStatus status;
        if(readHostStatus(packet,status)) {
            if(status.kind==5)continue;
            if(status.error)throw std::runtime_error(status.message);
            if(status.kind==3)pings.push_back(inputClockMicroseconds()-status.width);
            else if(status.kind==4)inputDelays.push_back(status.height);
            else { std::printf("%s\n",status.message.c_str()); fflush(stdout); }
        } else ++frames;
        }
        if(std::chrono::steady_clock::now()-started>=std::chrono::seconds(options.seconds?options.seconds:5))break;
    }
    std::sort(pings.begin(),pings.end());
    std::sort(inputDelays.begin(),inputDelays.end());
    std::printf("Frames received: %u; audio blocks: %u; Mac cursor updates: %u; median network RTT: %.2f ms; median input queue: %lu us\n",frames,audioBlocks,cursors,pings.empty()?0.0:pings[pings.size()/2]/1000.0,inputDelays.empty()?0:inputDelays[inputDelays.size()/2]);
    return frames?0:1;
}
