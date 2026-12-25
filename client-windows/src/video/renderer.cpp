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
#include <dxgi1_2.h>
#include <dxgi1_3.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "renderer.h"
#include "viewport.h"
using Microsoft::WRL::ComPtr;
static void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) { char text[200]; sprintf_s(text, "%s: HRESULT 0x%08lX", operation, static_cast<unsigned long>(hr)); throw std::runtime_error(text); }
}
struct Renderer::Impl {
    HWND window;
    std::mutex gpuAccess;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Texture2D> offscreenBack;
    HANDLE frameReady = nullptr;
    bool slotAvailable = false;
    bool offscreen=false;
    ComPtr<ID3D11VideoDevice> video;
    ComPtr<ID3D11VideoContext> videoContext;
    ComPtr<ID3D11VideoProcessorEnumerator> enumerator;
    ComPtr<ID3D11VideoProcessor> processor;
    UINT outWidth = 0, outHeight = 0;
    explicit Impl(HWND hwnd,bool hidden) : window(hwnd),offscreen(hidden) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = 1920; desc.BufferDesc.Height = 1080;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2; desc.OutputWindow = hwnd; desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        D3D_FEATURE_LEVEL level;
        if(offscreen)check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
            D3D11_CREATE_DEVICE_VIDEO_SUPPORT|D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,&level,&context),"Off-screen D3D11 device");
        else check(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr, 0, D3D11_SDK_VERSION, &desc, &swap, &device, &level, &context), "D3D11 device");
        ComPtr<ID3D10Multithread> multithread;
        check(context.As(&multithread), "D3D multithread");
        multithread->SetMultithreadProtected(TRUE);
        check(device.As(&video), "Video device");
        if(!offscreen){
        ComPtr<IDXGIDevice1> dxgi;
        if (SUCCEEDED(device.As(&dxgi))) check(dxgi->SetMaximumFrameLatency(1), "Set presentation queue depth");
        ComPtr<IDXGISwapChain2> swap2;
        check(swap.As(&swap2),"Waitable swap chain");
        check(swap2->SetMaximumFrameLatency(1),"Set swap chain latency");
        frameReady=swap2->GetFrameLatencyWaitableObject();
        if(!frameReady)throw std::runtime_error("Presentation readiness is unavailable");
        }
        check(context.As(&videoContext), "Video context");
        clearToBlack(true);
    }
    void resizeOffscreen(UINT width,UINT height){
        D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;
        desc.MipLevels=1;desc.ArraySize=1;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        offscreenBack.Reset();check(device->CreateTexture2D(&desc,nullptr,&offscreenBack),"Off-screen render target");
    }
    ComPtr<ID3D11Texture2D> backBuffer(){
        if(offscreen){if(!offscreenBack)resizeOffscreen(1920,1080);return offscreenBack;}
        ComPtr<ID3D11Texture2D> back;check(swap->GetBuffer(0,IID_PPV_ARGS(&back)),"backbuffer");return back;
    }
    void clearBackBuffer() {
        auto back=backBuffer();
        ComPtr<ID3D11RenderTargetView> target;
        check(device->CreateRenderTargetView(back.Get(),nullptr,&target),"black render target");
        const float black[4]={0,0,0,1};context->ClearRenderTargetView(target.Get(),black);
    }
    void clearToBlack(bool present) {
        clearBackBuffer();
        if(present&&!offscreen)check(swap->Present(0,0),"present black");
    }
    ~Impl() {
        // Teardown cannot throw, including when its child HWND has just closed.
        if(IsWindow(window))try{clearToBlack(true);}catch(...){}
        if(frameReady)CloseHandle(frameReady);
    }
    void save(ID3D11Texture2D* texture, const std::string& snapshot) {
        D3D11_TEXTURE2D_DESC desc{}; texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ; desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging; check(device->CreateTexture2D(&desc, nullptr, &staging), "snapshot texture");
        context->CopyResource(staging.Get(), texture);
        D3D11_MAPPED_SUBRESOURCE mapped{}; check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "snapshot map");
        BITMAPFILEHEADER file{}; BITMAPINFOHEADER header{};
        header.biSize = sizeof(header); header.biWidth = desc.Width; header.biHeight = -static_cast<LONG>(desc.Height);
        header.biPlanes = 1; header.biBitCount = 32; header.biCompression = BI_RGB;
        file.bfType = 0x4d42; file.bfOffBits = sizeof(file) + sizeof(header); file.bfSize = file.bfOffBits + desc.Width * desc.Height * 4;
        std::ofstream out(snapshot, std::ios::binary);
        out.write(reinterpret_cast<char*>(&file), sizeof(file)); out.write(reinterpret_cast<char*>(&header), sizeof(header));
        for (UINT y = 0; y < desc.Height; ++y) out.write(static_cast<char*>(mapped.pData) + y * mapped.RowPitch, desc.Width * 4);
        context->Unmap(staging.Get(), 0);
        if (!out) throw std::runtime_error("Cannot write snapshot");
        std::printf("Saved rendered frame to %s\n", snapshot.c_str());
    }
    bool render(IMFSample* sample, UINT width, UINT height, const std::string& snapshot) {
        ComPtr<IMFMediaBuffer> buffer; check(sample->GetBufferByIndex(0, &buffer), "decoded buffer");
        ComPtr<IMFDXGIBuffer> dxgi;
        check(buffer.As(&dxgi), "GPU decoded surface (hardware path required)");
        ComPtr<ID3D11Texture2D> texture; UINT slice = 0;
        check(dxgi->GetResource(IID_PPV_ARGS(&texture)), "decoded texture");
        dxgi->GetSubresourceIndex(&slice);
        RECT rect{}; GetClientRect(window, &rect);
        UINT w = static_cast<UINT>(rect.right), h = static_cast<UINT>(rect.bottom);
        if (!w || !h || IsIconic(window)) return false;
        if (w != outWidth || h != outHeight) {
            if(offscreen)resizeOffscreen(w,h);
            else check(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT), "resize swapchain");
            outWidth = w; outHeight = h; processor.Reset(); enumerator.Reset();
        }
        if (!processor) {
            D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
            content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
            content.InputWidth = width; content.InputHeight = height;
            content.OutputWidth = w; content.OutputHeight = h;
            content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
            check(video->CreateVideoProcessorEnumerator(&content, &enumerator), "video processor enumerate");
            check(video->CreateVideoProcessor(enumerator.Get(), 0, &processor), "video processor");
            // Desktop pixels should not receive driver video enhancements.
            videoContext->VideoProcessorSetStreamAutoProcessingMode(processor.Get(), 0, FALSE);
            D3D11_VIDEO_PROCESSOR_COLOR_SPACE outputColor{};
            outputColor.RGB_Range = 0;
            outputColor.YCbCr_Matrix = 1;
            outputColor.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
            videoContext->VideoProcessorSetOutputColorSpace(processor.Get(), &outputColor);
        }
        auto back=backBuffer();
        clearBackBuffer();
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC in{};
        in.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D; in.Texture2D.ArraySlice = slice;
        ComPtr<ID3D11VideoProcessorInputView> input;
        check(video->CreateVideoProcessorInputView(texture.Get(), enumerator.Get(), &in, &input), "video input view");
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC out{}; out.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11VideoProcessorOutputView> output;
        check(video->CreateVideoProcessorOutputView(back.Get(), enumerator.Get(), &out, &output), "video output view");
        RECT source{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        RECT dest = videoViewport(w, h, width, height);
        D3D11_VIDEO_COLOR background{}; background.RGBA.A = 1;
        videoContext->VideoProcessorSetOutputBackgroundColor(processor.Get(), FALSE, &background);
        videoContext->VideoProcessorSetStreamSourceRect(processor.Get(), 0, TRUE, &source);
        videoContext->VideoProcessorSetStreamDestRect(processor.Get(), 0, TRUE, &dest);
        videoContext->VideoProcessorSetStreamFrameFormat(processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE color{};
        color.YCbCr_Matrix = 1;
        color.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
        videoContext->VideoProcessorSetStreamColorSpace(processor.Get(), 0, &color);
        D3D11_VIDEO_PROCESSOR_STREAM stream{}; stream.Enable = TRUE; stream.pInputSurface = input.Get();
        check(videoContext->VideoProcessorBlt(processor.Get(), output.Get(), 0, 1, &stream), "GPU video conversion");
        if (!snapshot.empty()) save(back.Get(), snapshot);
        if(offscreen)context->Flush();else check(swap->Present(0, 0), "present");
        slotAvailable = false;
        return true;
    }
};
Renderer::Renderer(HWND window,bool offscreen) : impl(std::make_unique<Impl>(window,offscreen)) {}
Renderer::~Renderer() = default;
ID3D11Device* Renderer::device() const { return impl->device.Get(); }
std::mutex& Renderer::gpuMutex(){return impl->gpuAccess;}
void Renderer::resetFormat() { std::lock_guard lock(impl->gpuAccess);impl->processor.Reset(); impl->enumerator.Reset(); }
bool Renderer::waitForFrame(DWORD timeout) {
    if(impl->offscreen)return true;
    if(impl->slotAvailable)return true;
    auto result=WaitForSingleObject(impl->frameReady,timeout);
    if(result==WAIT_FAILED)throw std::runtime_error("Presentation wait failed");
    if(result==WAIT_OBJECT_0)impl->slotAvailable=true;
    return result==WAIT_OBJECT_0;
}
bool Renderer::render(IMFSample* sample, unsigned width, unsigned height, const std::string& snapshot) { std::lock_guard lock(impl->gpuAccess);return impl->render(sample, width, height, snapshot); }
