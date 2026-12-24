#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include <stdexcept>
#include "../src/input/local_modifiers.h"
#include "../src/input/keyboard_map.h"
#include "../src/input/shortcuts.h"
#include "../src/input/input_sender.h"
#include "../src/transport/host_status.h"
#include "../src/video/viewport.h"
#include "../src/audio/audio_packet.h"
#include "../src/input/remote_cursor.h"
#include "../src/input/cursor_size.h"
void require(bool result,const char* label) { if (!result) throw std::runtime_error(label); }
int main() {
    try {
        LocalModifiers state;
        auto hostCursor=cursorSize(32,24,8,6,CursorMode::host,3840,2160,1920,1080,48);
        require(hostCursor.width==32 && hostCursor.height==24 && hostCursor.x==8 && hostCursor.y==6,"Host cursor retains native size and hotspot");
        auto clientCursor=cursorSize(32,24,8,6,CursorMode::client,3840,2160,1920,1080,48);
        require(clientCursor.width==48 && clientCursor.height==36 && clientCursor.x==12 && clientCursor.y==9,"Client cursor follows Windows DPI and preserves aspect and hotspot");
        auto smallCursor=cursorSize(32,24,8,6,CursorMode::scaled,3840,2160,1920,1080,48);
        require(smallCursor.width==16 && smallCursor.height==12 && smallCursor.x==4 && smallCursor.y==3,"Scaled cursor follows downscaled video");
        auto largeCursor=cursorSize(32,24,8,6,CursorMode::scaled,1920,1080,3840,2160,48);
        require(largeCursor.width==64 && largeCursor.height==48 && largeCursor.x==16 && largeCursor.y==12,"Scaled cursor enlarges with video");
        auto letterboxCursor=cursorSize(32,24,8,6,CursorMode::scaled,1920,1080,1920,2160,48);
        require(letterboxCursor.width==32 && letterboxCursor.height==24,"Cursor scale excludes letterbox padding");
        auto boundedCursor=cursorSize(32,24,31,23,CursorMode::scaled,320,180,16000,9000,48);
        require(boundedCursor.width==256 && boundedCursor.height==192 && boundedCursor.x<256 && boundedCursor.y<192,"Cursor dimensions and hotspot remain bounded");
        std::vector<unsigned char> cursor(36);cursor[0]='A';cursor[1]='R';cursor[2]='C';cursor[3]='C';cursor[7]=2;cursor[11]=2;
        unsigned cursorWidth=0,cursorHeight=0,hotX=0,hotY=0;
        require(cursorPacket(cursor,cursorWidth,cursorHeight,hotX,hotY)&&cursorWidth==2&&cursorHeight==2,"Mac cursor metadata");
        cursor[15]=3;bool invalidCursor=false;try{cursorPacket(cursor,cursorWidth,cursorHeight,hotX,hotY);}catch(...){invalidCursor=true;}require(invalidCursor,"Reject cursor hotspot outside image");
        std::vector<unsigned char> pcm(48);pcm[0]='A';pcm[1]='R';pcm[2]='C';pcm[3]='A';pcm[6]=0xbb;pcm[7]=0x80;pcm[11]=2;pcm[15]=4;
        unsigned audioRate=0,audioFrames=0;
        require(audioPacket(pcm,audioRate,audioFrames)&&audioRate==48000&&audioFrames==4,"Stereo PCM framing must preserve rate and frame count");
        pcm.pop_back();bool malformed=false;try{audioPacket(pcm,audioRate,audioFrames);}catch(...){malformed=true;}require(malformed,"Reject truncated PCM before playback");
        require(localShortcut(VK_OEM_8,0x29,true,false,true,false)==LocalShortcut::disconnect,"Ctrl+Alt disconnect must work with layout-dependent OEM key");
        require(localShortcut(VK_OEM_3,0x29,true,true,false,false)==LocalShortcut::none,"Old Ctrl+Shift disconnect must no longer be reserved");
        require(localShortcut(VK_OEM_3,0x29,false,true,false,false)==LocalShortcut::none,"Disconnect requires Control and Alt");
        state.passed(VK_LCONTROL,true); state.passed(VK_LSHIFT,true);
        auto release=state.takeReleases();
        require(release.size()==2 && release[0]==VK_LCONTROL && release[1]==VK_LSHIFT,"Immersive entry must balance local Ctrl/Shift downs");
        require(state.takeReleases().empty(),"Cleanup must not release modifiers twice or touch unrelated apps");
        state.passed(VK_LMENU,true); state.passed(VK_LMENU,false);
        require(state.takeReleases().empty(),"Already released Alt must not be synthesized again");
        state.passed('A',true);
        require(state.takeReleases().empty(),"Ordinary local keys must not be globally released");
        require(macKey(0x5b,true,false)==55u && macKey(0x1d,false,false)==59u && macKey(0x38,false,false)==58u,"Parsec default modifier mapping");
        require(macKey(0x5b,true,true)==59u && macKey(0x1d,false,true)==55u,"Optional Command/Control swap");
        require(macKey(0x36,true,false)==60u && macKey(0x1d,true,false)==62u,"Right modifier identity");
        auto packet=InputPacket{InputKind::configure,2560,1440,20,1}.bytes();
        require(packet[0]=='A' && packet[3]=='I' && packet[7]==7 && packet[10]==10 && packet[14]==5 && packet[15]==160 && packet[19]==20 && packet[23]==1,"Configuration wire encoding");
        std::vector<unsigned char> body{'A','R','C','S',0,0,0,1,0,0,10,0,0,0,5,160,0,0,0,20,0,0,0,0,'O','K'};
        HostStatus status;
        require(readHostStatus(body,status) && status.width==2560 && status.height==1440 && status.bitrate==20 && status.message=="OK","Host acknowledgement parsing");
        require(!readHostStatus({0,0,0,1,9},status),"Video packet must not be consumed as status");
        body[7]=5;require(readHostStatus(body,status)&&status.kind==5&&!status.error,"Desktop events need distinct non-media framing");
        auto drag=InputPacket{InputKind::desktopDrag,65535,123,2,0xFEDCBA98}.bytes();
        require(drag[7]==12&&drag[8]==0&&drag[10]==255&&drag[11]==255&&drag[19]==2&&drag[20]==0xFE&&drag[23]==0x98,"Native drag phases and nonces must preserve wire order");
        auto area=videoViewport(1000,1000,2560,1440);
        require(area.left==0 && area.right==1000 && area.top>200 && area.bottom<800,"Aspect ratio must govern display and pointer mapping");
        std::puts("PASS: modifier handoff, mappings, session protocol, host status, viewport"); return 0;
    } catch (const std::exception& error) { std::fprintf(stderr,"FAIL: %s\n",error.what()); return 1; }
}
