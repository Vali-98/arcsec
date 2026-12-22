#include "audio_player.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <ks.h>
#include <ksmedia.h>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <algorithm>
using Microsoft::WRL::ComPtr;
namespace {void check(HRESULT result){if(FAILED(result))throw std::runtime_error("Windows audio output is unavailable. Check the default playback device.");}}
AudioPlayer::AudioPlayer():thread([this]{run();}){}
AudioPlayer::~AudioPlayer(){{std::lock_guard lock(mutex);stopping=true;}changed.notify_one();thread.join();}
void AudioPlayer::push(const std::vector<unsigned char>& bytes,unsigned rate,unsigned frames) {
    std::lock_guard lock(mutex);
    // Keep no more than roughly 60 ms of network audio; discard stale PCM.
    const auto limit=rate*60/1000;
    const auto skip=frames>limit?frames-limit:0;
    frames-=skip;
    size_t queued=0;for(const auto& block:queue)queued+=block.frames;
    while(!queue.empty() && queued+frames>rate*60/1000){queued-=queue.front().frames;queue.pop_front();}
    queue.push_back({std::vector<unsigned char>(bytes.begin()+16+skip*8,bytes.end()),rate,frames});changed.notify_one();
}
void AudioPlayer::run() {
    bool initialized=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    try {
        if(!initialized)throw std::runtime_error("Cannot initialize audio output");
        ComPtr<IMMDeviceEnumerator> enumerator;ComPtr<IMMDevice> device;ComPtr<IAudioClient> client;ComPtr<IAudioRenderClient> output;
        unsigned currentRate=0;UINT32 capacity=0;
        for(;;) {
            Block block;
            {std::unique_lock lock(mutex);changed.wait(lock,[&]{return stopping||!queue.empty();});if(stopping)break;block=std::move(queue.front());queue.pop_front();}
            if(block.rate!=currentRate) {
                if(client)client->Stop();output.Reset();client.Reset();device.Reset();enumerator.Reset();
                check(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&enumerator)));
                check(enumerator->GetDefaultAudioEndpoint(eRender,eConsole,&device));check(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,&client));
                WAVEFORMATEXTENSIBLE format{};format.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;format.Format.nChannels=2;format.Format.nSamplesPerSec=block.rate;format.Format.wBitsPerSample=32;format.Format.nBlockAlign=8;format.Format.nAvgBytesPerSec=block.rate*8;format.Format.cbSize=22;format.Samples.wValidBitsPerSample=32;format.dwChannelMask=SPEAKER_FRONT_LEFT|SPEAKER_FRONT_RIGHT;format.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
                check(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,300000,0,&format.Format,nullptr));
                check(client->GetBufferSize(&capacity));check(client->GetService(IID_PPV_ARGS(&output)));check(client->Start());currentRate=block.rate;
            }
            unsigned offset=0;
            while(offset<block.frames) {
                {std::lock_guard lock(mutex);if(stopping)break;}
                UINT32 padding=0;check(client->GetCurrentPadding(&padding));auto count=std::min(capacity-padding,block.frames-offset);
                if(!count){std::unique_lock lock(mutex);changed.wait_for(lock,std::chrono::milliseconds(2),[&]{return stopping;});continue;}
                BYTE* buffer=nullptr;check(output->GetBuffer(count,&buffer));std::memcpy(buffer,block.bytes.data()+offset*8,count*8);check(output->ReleaseBuffer(count,0));offset+=count;
            }
        }
        if(client)client->Stop();
    } catch(const std::exception& error) {std::fprintf(stderr,"WARNING: %s\n",error.what());std::fflush(stderr);}
    if(initialized)CoUninitialize();
}
