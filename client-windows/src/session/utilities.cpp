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
    std::vector<unsigned> hostEncode;unsigned hostSkipped=0;
    auto receiveReport=std::chrono::steady_clock::now();unsigned reportFrames=0;
    auto started=std::chrono::steady_clock::now();
    InputSender sender(channel,[&]{channel.shutdown();});
    sender.post({InputKind::configure,options.width,options.height,options.bitrate,(options.width?1u:0u)|(options.player.performance&&channel.performanceSupported()?2u:0u)|(channel.isUDP()?4u:0u)|(options.noAudio?8u:0u)|(options.player.frameRate<<8)});
    std::vector<unsigned char> packet;
    while(channel.receiveVideo(packet)) {
        HostFrameTiming timing;if(readFrameTiming(packet,timing)){hostEncode.push_back(timing.encode);hostSkipped=timing.skipped;continue;}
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
        if(options.player.performance&&std::chrono::steady_clock::now()-receiveReport>=std::chrono::seconds(1)){
            auto now=std::chrono::steady_clock::now();double interval=std::chrono::duration<double>(now-receiveReport).count();
            std::printf("RECEIVE fps=%.1f\n",(frames-reportFrames)/interval);std::fflush(stdout);receiveReport=now;reportFrames=frames;
        }
        if(std::chrono::steady_clock::now()-started>=std::chrono::seconds(options.seconds?options.seconds:5))break;
    }
    std::sort(pings.begin(),pings.end());
    std::sort(inputDelays.begin(),inputDelays.end());
    auto duration=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
    if(!hostEncode.empty())std::printf("Host encode p50 %.2f ms, p95 %.2f ms; skipped captures %u\n",timingPercentile(hostEncode,50)/1000.0,timingPercentile(hostEncode,95)/1000.0,hostSkipped);
    if(channel.isUDP()){
        auto stats=channel.datagramStatistics();
        std::printf("UDP: %.1f frames/s; %.2f Mbps received; RTT %.2f ms; retransmits %llu; expired %llu; queued %zu bytes\n",
            frames/duration,stats.receivedBytes*8.0/duration/1'000'000,stats.rttUs/1000.0,static_cast<unsigned long long>(stats.retransmitted),static_cast<unsigned long long>(stats.expired),stats.pendingBytes);
    }
    std::printf("Frames received: %u; audio blocks: %u; Mac cursor updates: %u; median network RTT: %.2f ms; median input queue: %lu us\n",frames,audioBlocks,cursors,pings.empty()?0.0:pings[pings.size()/2]/1000.0,inputDelays.empty()?0:inputDelays[inputDelays.size()/2]);
    return frames?0:1;
}
