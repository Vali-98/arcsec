#pragma once
#include <windows.h>
#include <stdexcept>

class StreamInstance {
public:
    StreamInstance() {
        handle=CreateMutexW(nullptr,TRUE,L"Local\\Arcsec.Stream.v1");
        if(!handle)throw std::runtime_error("Cannot reserve the stream session");
        if(GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(handle);handle=nullptr;throw std::runtime_error("Arcsec already has an active stream");}
    }
    ~StreamInstance(){if(handle){ReleaseMutex(handle);CloseHandle(handle);}}
    StreamInstance(const StreamInstance&)=delete;
    StreamInstance& operator=(const StreamInstance&)=delete;
private:
    HANDLE handle=nullptr;
};
