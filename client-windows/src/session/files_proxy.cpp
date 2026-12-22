#include "options.h"
#include <io.h>
#include <fcntl.h>
#include <thread>
#include <atomic>
#include <cstdio>
#include <cstring>

// Binary stdin/stdout bridge: UI owns JSON and file operations, native code
// owns the pinned TLS channel and protected credential. No secrets cross IPC.
int runFilesProxy(const Options& options) {
    Connection channel(options.connection);
    _setmode(_fileno(stdin),_O_BINARY); _setmode(_fileno(stdout),_O_BINARY);
    if(std::fwrite("ARCF",1,4,stdout)!=4)throw std::runtime_error("Cannot open file bridge");
    std::fflush(stdout); std::atomic<bool> failed=false;
    std::thread upload([&] {
        uint32_t header;
        while(std::fread(&header,1,4,stdin)==4) {
            auto size=ntohl(header);
            if(!size || size>65536) { failed=true; break; }
            std::vector<unsigned char> bytes(size+4);
            std::memcpy(bytes.data(),&header,4);
            if(std::fread(bytes.data()+4,1,size,stdin)!=size || !channel.sendBytes(bytes)) { failed=true; break; }
        }
        if(failed)channel.shutdown();
    });
    try {
        std::vector<unsigned char> bytes;
        while(channel.receiveVideo(bytes)) {
            auto header=htonl(static_cast<uint32_t>(bytes.size()));
            if(std::fwrite(&header,1,4,stdout)!=4 || std::fwrite(bytes.data(),1,bytes.size(),stdout)!=bytes.size()) { failed=true; break; }
            std::fflush(stdout);
        }
    } catch(...) { failed=true; }
    channel.shutdown();
    // On a remote failure, unblock an upload which is waiting for UI input.
    CancelSynchronousIo(upload.native_handle()); upload.join();
    if(failed)throw std::runtime_error("Shared-folder connection failed");
    return 0;
}
