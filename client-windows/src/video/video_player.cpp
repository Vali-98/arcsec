#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <codecapi.h>
#include <wmcodecdsp.h>
#include <d3d11.h>
#include <d3d10.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <deque>
#include "video_player.h"
#include "renderer.h"
#include "frame_presenter.h"
#include "../window_messages.h"
using Microsoft::WRL::ComPtr;
static void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) { char text[200]; sprintf_s(text, "%s: HRESULT 0x%08lX", operation, static_cast<unsigned long>(hr)); throw std::runtime_error(text); }
}
struct VideoPlayer::Impl {
    HWND window;
    Renderer renderer;
    PlayerOptions options;
    std::atomic<bool>& stopping;
    std::atomic<unsigned>& presentedFrames;
    ComPtr<IMFDXGIDeviceManager> manager;
    ComPtr<IMFTransform> decoder;
    std::unique_ptr<FramePresenter> presenter;
    UINT width = 1920, height = 1080;
    LONGLONG inputCount = 0;
    std::deque<std::pair<LONGLONG,FrameTiming>> timings;
    unsigned frames = 0;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
public:
    explicit Impl(HWND hwnd, PlayerOptions config, std::atomic<bool>& stop, std::atomic<unsigned>& count) : window(hwnd), renderer(hwnd), options(std::move(config)), stopping(stop), presentedFrames(count) {
        UINT token;
        check(MFCreateDXGIDeviceManager(&token, &manager), "DXGI manager");
        check(manager->ResetDevice(renderer.device(), token), "DXGI reset");
        check(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&decoder)), "H264 decoder");
        ComPtr<IMFAttributes> attributes;
        check(decoder->GetAttributes(&attributes), "decoder attributes");
        attributes->SetUINT32(MF_LOW_LATENCY, TRUE);
        check(decoder->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, reinterpret_cast<ULONG_PTR>(manager.Get())), "decoder D3D manager");
        ComPtr<ICodecAPI> codec;
        if (SUCCEEDED(decoder.As(&codec))) {
            VARIANT low{}; low.vt = VT_UI4; low.ulVal = 1;
            codec->SetValue(&CODECAPI_AVLowLatencyMode, &low);
        }
        ComPtr<IMFMediaType> input;
        check(MFCreateMediaType(&input), "input media type");
        input->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        MFSetAttributeSize(input.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(input.Get(), MF_MT_FRAME_RATE, 60, 1);
        input->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        check(decoder->SetInputType(0, input.Get(), 0), "set H264 input");
        setOutput();
        check(decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0), "begin streaming");
        check(decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0), "start stream");
        std::puts("D3D11 + Media Foundation decoder ready"); fflush(stdout);
        presenter=std::make_unique<FramePresenter>(renderer,window,options,stopping,presentedFrames);
    }
    void setOutput() {
        for (DWORD i = 0;; ++i) {
            ComPtr<IMFMediaType> type;
            check(decoder->GetOutputAvailableType(0, i, &type), "enumerate output");
            GUID subtype{}; type->GetGUID(MF_MT_SUBTYPE, &subtype);
            if (subtype == MFVideoFormat_NV12) {
                check(decoder->SetOutputType(0, type.Get(), 0), "set NV12 output");
                MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
                // H.264 pads 1080 to 1088 rows. Honor the display aperture.
                MFVideoArea aperture{};
                if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&aperture), sizeof(aperture), nullptr)) &&
                    aperture.Area.cx > 0 && aperture.Area.cy > 0) {
                    width = aperture.Area.cx; height = aperture.Area.cy;
                }
                std::printf("NV12 output: %ux%u\n", width, height); fflush(stdout);
                PostMessage(window, Messages::videoSize, width, height);
                return;
            }
        }
    }
    void push(const std::vector<BYTE>& bytes, FrameTiming timing) {
        if(options.performance)timing.inputAt=performanceNow();
        ComPtr<IMFSample> sample; ComPtr<IMFMediaBuffer> buffer;
        check(MFCreateSample(&sample), "create input sample");
        check(MFCreateMemoryBuffer(static_cast<DWORD>(bytes.size()), &buffer), "input buffer");
        BYTE* data; check(buffer->Lock(&data, nullptr, nullptr), "input lock");
        memcpy(data, bytes.data(), bytes.size()); buffer->Unlock();
        buffer->SetCurrentLength(static_cast<DWORD>(bytes.size())); sample->AddBuffer(buffer.Get());
        auto timestamp=inputCount++ * 10'000'000 / 60;
        sample->SetSampleTime(timestamp); sample->SetSampleDuration(10'000'000 / 60);
        HRESULT hr = decoder->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) { drain(); hr = decoder->ProcessInput(0, sample.Get(), 0); }
        check(hr, "decode input");
        if(options.performance){if(timings.size()==128)timings.pop_front();timings.emplace_back(timestamp,timing);}
        drain();
    }
    void drain() {
        for (;;) {
            MFT_OUTPUT_STREAM_INFO info{}; check(decoder->GetOutputStreamInfo(0, &info), "output info");
            ComPtr<IMFSample> allocated;
            if (!(info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)) {
                check(MFCreateSample(&allocated), "output sample");
                ComPtr<IMFMediaBuffer> buffer;
                check(MFCreateMemoryBuffer(info.cbSize, &buffer), "output allocation");
                allocated->AddBuffer(buffer.Get());
            }
            MFT_OUTPUT_DATA_BUFFER output{}; output.pSample = allocated.Get();
            DWORD status = 0;
            HRESULT hr = decoder->ProcessOutput(0, 1, &output, &status);
            if (output.pEvents) output.pEvents->Release();
            ComPtr<IMFSample> supplied;
            if (!allocated && output.pSample) supplied.Attach(output.pSample);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return;
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) { setOutput(); continue; }
            check(hr, "decode output");
            if (output.pSample) {
                FrameTiming timing;
                if(options.performance){
                    LONGLONG timestamp=0;
                    if(SUCCEEDED(output.pSample->GetSampleTime(&timestamp))){
                        while(!timings.empty()&&timings.front().first<timestamp)timings.pop_front();
                        if(!timings.empty()&&timings.front().first==timestamp){timing=timings.front().second;timings.pop_front();}
                    }
                    timing.outputAt=performanceNow();if(!timing.inputAt)timing.inputAt=timing.outputAt;
                }
                presenter->submit(output.pSample,width,height,timing);
            }
            if (stopping) return;
        }
    }

};


VideoPlayer::VideoPlayer(HWND window, PlayerOptions options, std::atomic<bool>& stopping, std::atomic<unsigned>& frames) : impl(std::make_unique<Impl>(window, std::move(options), stopping, frames)) {}
VideoPlayer::~VideoPlayer() = default;
void VideoPlayer::push(const std::vector<BYTE>& bytes, FrameTiming timing) { impl->push(bytes,timing); }
