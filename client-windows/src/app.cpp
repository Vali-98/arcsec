#include <winsock2.h>
#include <windows.h>
#include <mfapi.h>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include "transport/connection.h"
#include "video/video_player.h"
#include "input/input_controller.h"
#include "transport/host_status.h"
#include "window_messages.h"
#include "session/options.h"
#include "session/single_instance.h"
#include "video/fullscreen.h"
#include "audio/audio_packet.h"
#include "audio/audio_player.h"
#include "input/remote_cursor.h"
#include "input/cursor_display.h"
#include "input/input_clock.h"
#include "input/file_drop_receiver.h"

namespace {
std::atomic<bool> stopping = false;
std::atomic<unsigned> presentedFrames = 0;
Connection* connection = nullptr;
InputController* input = nullptr;
InputSender* inputSender = nullptr;
CursorDisplay* cursorDisplay = nullptr;
Fullscreen fullscreen;
std::atomic<int>* runResult=nullptr;
LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if(message==WM_GETDLGCODE)return DLGC_WANTALLKEYS|DLGC_WANTARROWS|DLGC_WANTTAB|DLGC_WANTCHARS;
    if(message==WM_MOUSEACTIVATE){if(GetPropW(GetAncestor(hwnd,GA_ROOT),L"ArcsecMenuOpen"))return MA_NOACTIVATEANDEAT;SetFocus(hwnd);return MA_ACTIVATE;}
    if(message==WM_APP+16){if(runResult)*runResult=1;PostMessage(hwnd,WM_CLOSE,0,0);return 0;}
    if (cursorDisplay && (message==Messages::cursorImage || message==Messages::cursorMode || message==WM_SIZE || message==WM_DPICHANGED || message==WM_DPICHANGED_AFTERPARENT || message==Messages::videoSize)) {
        try {
            if(message==Messages::cursorMode && w<=static_cast<unsigned>(CursorMode::scaled))cursorDisplay->setMode(static_cast<CursorMode>(w));
            else if(message==Messages::videoSize)cursorDisplay->setVideoSize(static_cast<unsigned>(w),static_cast<unsigned>(l));
            else cursorDisplay->refresh();
        } catch(const std::exception& error) {
            std::fprintf(stderr,"ERROR: %s\n",error.what());fflush(stderr);if(runResult)*runResult=1;PostMessage(hwnd,WM_CLOSE,0,0);
        }
        if(message==Messages::cursorImage || message==Messages::cursorMode)return 0;
    }
    if (message==Messages::fullscreen || (message==WM_SYSCOMMAND && (w&0xfff0)==0xe000)) { auto root=GetAncestor(hwnd,GA_ROOT);if(root!=hwnd)PostMessage(root,Messages::fullscreen,0,0);else fullscreen.toggle(hwnd); return 0; }
    if (message == Messages::videoSize) { if (input) input->setVideoSize(static_cast<unsigned>(w), static_cast<unsigned>(l)); return 0; }
    if (message == Messages::bitrate && inputSender && w >= 2 && w <= 100) { inputSender->post({InputKind::bitrate, static_cast<unsigned>(w)}); return 0; }
    if(message==Messages::desktopDrag && inputSender){
        auto origin=static_cast<uint64_t>(w),state=static_cast<uint64_t>(l);
        inputSender->post({InputKind::desktopDrag,static_cast<unsigned>(origin&65535),static_cast<unsigned>((origin>>16)&65535),static_cast<unsigned>(state&65535),static_cast<unsigned>((state>>16)&0xffffffffu)});return 0;
    }
    if (message == Messages::bitrateAccepted) {
        wchar_t title[200]; swprintf_s(title,L"Arcsec | %ux%u | %u Mbps | keyboard %s",
            static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(GetPropW(hwnd,L"ArcsecWidth"))),
            static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(GetPropW(hwnd,L"ArcsecHeight"))),static_cast<unsigned>(w),
            GetPropW(hwnd,L"ArcsecImmersive")?L"IMMERSIVE":L"normal");
        SetWindowTextW(hwnd,title); return 0;
    }
    if (input && input->handle(message, w, l)) return (message == WM_XBUTTONDOWN || message == WM_XBUTTONUP) ? TRUE : 0;
    if (message == WM_TIMER && w == 1) { KillTimer(hwnd, 1); PostMessage(hwnd, WM_CLOSE, 0, 0); return 0; }
    if (message == WM_DESTROY) {
        FileDropReceiver::revoke(hwnd);
        if(cursorDisplay)cursorDisplay->close();
        if (input) input->releaseAll();
        stopping = true;
        if (connection) connection->shutdown();
        PostQuitMessage(0); return 0;
    }
    if (message == WM_ERASEBKGND) { RECT area{};GetClientRect(hwnd,&area);FillRect(reinterpret_cast<HDC>(w),&area,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));return 1; }
    return DefWindowProc(hwnd, message, w, l);
}
void receiveVideo(HWND window, const Options& options, std::atomic<int>& result) {
    bool com = false, mf = false;
    try {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) throw std::runtime_error("COM startup failed");
        com = true;
        if (FAILED(MFStartup(MF_VERSION))) throw std::runtime_error("Media Foundation startup failed");
        mf = true;
        {
            VideoPlayer player(window, options.player, stopping, presentedFrames);
            AudioPlayer audio;
            std::ofstream record;
            if (!options.recording.empty()) {
                record.open(options.recording, std::ios::binary);
                if (!record) throw std::runtime_error("Cannot open recording file");
            }
            std::vector<unsigned char> bytes;
            HostFrameTiming hostTiming;
            while (!stopping) {
                uint32_t bodyReadUs=0;
                if (!connection->receiveVideo(bytes,options.player.performance?&bodyReadUs:nullptr)) { if (!stopping) throw std::runtime_error("Stream disconnected"); break; }
                if(readFrameTiming(bytes,hostTiming))continue;
                unsigned audioRate=0,audioFrames=0;
                if(audioPacket(bytes,audioRate,audioFrames)){if(!options.noAudio)audio.push(bytes,audioRate,audioFrames);continue;}
                unsigned cw=0,ch=0,cx=0,cy=0;
                if(cursorPacket(bytes,cw,ch,cx,cy)){if(cursorDisplay)cursorDisplay->submit(bytes);continue;}
                HostStatus status;
                if (readHostStatus(bytes, status)) {
                    if(status.kind==5){
                        if(status.message.empty() || status.message.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=")!=std::string::npos)throw std::runtime_error("Invalid desktop event");
                        std::printf("DESKTOP_EVENT=%s\n",status.message.c_str());fflush(stdout);continue;
                    }
                    std::printf("%s\n", status.message.c_str()); fflush(stdout);
                    if (status.error) throw std::runtime_error(status.message);
                    if (status.kind==3) {
                        SetPropW(window,L"ArcsecRTT",reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>((inputClockMicroseconds()-status.width)/1000)));
                        continue;
                    }
                    if(status.kind==4){SetPropW(window,L"ArcsecInputQueueUs",reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(status.height)));continue;}
                    if(status.message.ends_with("; drop-target-v1"))PostMessage(window,Messages::shareTargetSupported,1,0);
                    SetPropW(window, L"ArcsecBitrate", reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(status.bitrate)));
                    SetPropW(window, L"ArcsecWidth", reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(status.width)));
                    SetPropW(window, L"ArcsecHeight", reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(status.height)));
                    PostMessage(window, Messages::videoSize, status.width, status.height);
                    PostMessage(window, Messages::bitrateAccepted, status.bitrate, 0);
                    continue;
                }
                if (record.is_open()) {
                    record.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                    if (!record) throw std::runtime_error("Cannot write recording");
                }
                FrameTiming timing;timing.host=hostTiming;timing.read=bodyReadUs;
                player.push(bytes,timing);hostTiming={};
            }
        }
    } catch (const std::exception& error) { std::fprintf(stderr, "ERROR: %s\n", error.what()); fflush(stderr); result = 1; }
    if (mf) MFShutdown();
    if (com) CoUninitialize();
    PostMessage(window, WM_CLOSE, 0, 0);
}
}
int arcsecStreamMain(int argc, char** argv) {
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        auto options = parseOptions(argc, argv);
        if(options.operation==Operation::dropProbe)return FileDropReceiver::runProbe(reinterpret_cast<HWND>(options.parentWindow));
        std::unique_ptr<StreamInstance> streamInstance;
        if(options.operation==Operation::stream || options.operation==Operation::headless)streamInstance=std::make_unique<StreamInstance>();
        if (options.operation != Operation::stream) return runUtility(options);
        Connection channel(options.connection); connection = &channel;
        auto instance = GetModuleHandle(nullptr);
        WNDCLASS wc{}; wc.hInstance = instance; wc.lpszClassName = L"ArcsecStream";
        wc.hIcon=LoadIcon(instance,MAKEINTRESOURCE(101));
        wc.lpfnWndProc = windowProc; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        if (!RegisterClass(&wc)) throw std::runtime_error("RegisterClass failed");
        auto parent=reinterpret_cast<HWND>(options.parentWindow);
        if(parent && !IsWindow(parent))throw std::runtime_error("Streaming parent window is unavailable");
        RECT bounds{};if(parent)GetClientRect(parent,&bounds);
        auto style=parent?WS_CHILD|WS_VISIBLE:WS_OVERLAPPEDWINDOW|(options.hidden?0:WS_VISIBLE);
        HWND window = CreateWindow(wc.lpszClassName, L"Arcsec | keyboard normal | Ctrl+Shift+I for immersive input", style, parent?0:options.windowX, parent?0:options.windowY, parent?bounds.right:1280, parent?bounds.bottom:760, parent, nullptr, instance, nullptr);
        if (!window) throw std::runtime_error("Window creation failed");
        FileDropReceiver dropReceiver(window);
        std::printf("WINDOW_HANDLE=%llu\n",static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(window)));fflush(stdout);
        if(!parent)AppendMenuW(GetSystemMenu(window,FALSE),MF_STRING,0xe000,L"Fullscreen\tF11");
        if (options.fullscreen && !parent) fullscreen.toggle(window);
        if (options.seconds) SetTimer(window, 1, options.seconds * 1000, nullptr);
        std::atomic<int> result = 0;
        runResult=&result;
        CursorDisplay cursors(window,options.cursorMode);cursorDisplay=&cursors;
        InputSender sender(channel, [&] {
            if (!stopping) {
                result = 1;
                std::fprintf(stderr, "ERROR: input transport failed or its queue overflowed\n"); fflush(stderr);
                PostMessage(window, WM_CLOSE, 0, 0);
            }
        });
        inputSender = &sender;
        sender.post({InputKind::configure, options.width, options.height, options.bitrate, (options.width ? 1u : 0u) | (options.player.performance && channel.performanceSupported() ? 2u : 0u)});
        InputController controller(window, sender, options.swapCommandControl); input = &controller;
        std::thread worker([&] { receiveVideo(window, options, result); });
        MSG message{};
        while (GetMessage(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessage(&message); }
        stopping = true; channel.shutdown(); worker.join(); input = nullptr; inputSender = nullptr;cursorDisplay=nullptr;
        std::printf("Total presented: %u frames\n", presentedFrames.load());
        if (!presentedFrames && !result) { std::fprintf(stderr, "No video frames received\n"); result = 1; }
        return result;
    } catch (const PairingRequired& error) { std::printf("PAIRING_REQUIRED=%s\n",error.fingerprint.c_str()); fflush(stdout); return 2; }
    catch (const std::exception& error) { std::fprintf(stderr, "ERROR: %s\n", error.what()); return 1; }
}
