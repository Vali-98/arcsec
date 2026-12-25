#include "connection.h"
#include "tls_channel.h"
#include "host_status.h"
#include <ws2tcpip.h>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <chrono>
Connection::Connection(int port):Connection(ConnectionOptions{L"127.0.0.1",static_cast<unsigned>(port)}) {}
Connection::Connection(const ConnectionOptions& options) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2,2), &data)) throw std::runtime_error("Winsock startup failed");
    try {
    ADDRINFOW hints{}; hints.ai_family=AF_UNSPEC; hints.ai_socktype=SOCK_STREAM;
    PADDRINFOW addresses=nullptr;
    if(GetAddrInfoW(options.host.c_str(),std::to_wstring(options.port).c_str(),&hints,&addresses))throw std::runtime_error("Cannot resolve host address");
    for(auto address=addresses;address;address=address->ai_next) {
        socket=::socket(address->ai_family,SOCK_STREAM,IPPROTO_TCP);
        u_long nonblocking=1; ioctlsocket(socket,FIONBIO,&nonblocking);
        auto result=::connect(socket,address->ai_addr,static_cast<int>(address->ai_addrlen));
        if(result!=0 && WSAGetLastError()==WSAEWOULDBLOCK) {
            fd_set writable,failed; FD_ZERO(&writable); FD_ZERO(&failed); FD_SET(socket,&writable); FD_SET(socket,&failed);
            timeval timeout{5,0}; result=select(0,nullptr,&writable,&failed,&timeout);
            int error=1,size=sizeof(error); getsockopt(socket,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&error),&size);
            result=result>0 && error==0 && FD_ISSET(socket,&writable)?0:-1;
        }
        if(result==0) { nonblocking=0; ioctlsocket(socket,FIONBIO,&nonblocking); break; }
        closesocket(socket); socket=INVALID_SOCKET;
    }
    FreeAddrInfoW(addresses);
    if(socket==INVALID_SOCKET)throw std::runtime_error("Cannot connect to host. Check its address, firewall, and host status.");
    BOOL yes = TRUE;
    setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&yes), sizeof(yes));
    DWORD timeout = 1000;
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    timeout=options.role==1?0:10000; setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),sizeof(timeout));
    tls=std::make_unique<TlsChannel>(socket); tls->handshake(options.host);
    auto pin=tls->fingerprint();
    if(options.fingerprint.empty() || options.fingerprint!=pin)throw PairingRequired(pin);
    std::array<unsigned char,64> authentication{};
    authentication[0]='A'; authentication[1]='R'; authentication[2]='C'; authentication[3]='A'; authentication[7]=1;
    authentication[11]=options.pairingCode.empty()?2:1;
    if(options.role>1)throw std::runtime_error("Invalid connection role");
    authentication[15]=static_cast<unsigned char>(options.role);
    std::copy(options.token.begin(),options.token.end(),authentication.begin()+16);
    if(options.pairingCode.size()>16)throw std::runtime_error("Invalid pairing code");
    std::copy(options.pairingCode.begin(),options.pairingCode.end(),authentication.begin()+48);
    if(!sendBytes(authentication))throw std::runtime_error("Authentication connection closed");
    std::vector<unsigned char> response; HostStatus status;
    if(!receiveVideo(response) || !readHostStatus(response,status) || status.error)throw std::runtime_error("Host rejected authentication. Pair this device again.");
    hostPerformance=status.message.find("performance-v1")!=std::string::npos;
    } catch(...) {
        tls.reset(); if(socket!=INVALID_SOCKET)closesocket(socket); WSACleanup(); throw;
    }
}
Connection::~Connection() { tls.reset(); closesocket(socket); WSACleanup(); }
void Connection::shutdown() { ::shutdown(socket, SD_BOTH); }
bool Connection::receive(void* output, size_t size) {
    return tls->receive(output,size);
}
bool Connection::receiveVideo(std::vector<unsigned char>& output, uint32_t* bodyReadUs) {
    uint32_t length;
    if (!receive(&length, sizeof(length))) return false;
    length = ntohl(length);
    if (!length || length > 16 * 1024 * 1024) throw std::runtime_error("Invalid video packet length");
    output.resize(length);
    auto start = bodyReadUs ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    if (!receive(output.data(), output.size())) return false;
    if(bodyReadUs)*bodyReadUs=static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
    return true;
}
bool Connection::sendBytes(std::span<const unsigned char> bytes) {
    return tls->send(bytes);
}
