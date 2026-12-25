#pragma once
#include <winsock2.h>
#include <cstdint>
#include <span>
#include <vector>
#include <memory>
#include <array>
#include <stdexcept>
#include <mutex>
#include <thread>
#include "statistics.h"
struct ConnectionOptions {
    std::wstring host=L"127.0.0.1";
    unsigned port=47990;
    std::string fingerprint;
    std::array<unsigned char,32> token{};
    std::string pairingCode;
    unsigned role=0; // 0 streaming, 1 desktop and file transfer RPC
    bool datagrams=true;
};
class PairingRequired : public std::runtime_error {
public:
    explicit PairingRequired(std::string value):std::runtime_error("Verify the host fingerprint and pair this device"),fingerprint(std::move(value)){}
    std::string fingerprint;
};
class TlsChannel;
class DatagramLink;
class Connection {
public:
    explicit Connection(int port);
    explicit Connection(const ConnectionOptions&);
    ~Connection();
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    bool receiveVideo(std::vector<unsigned char>&, uint32_t* bodyReadUs = nullptr);
    bool sendBytes(std::span<const unsigned char>);
    void shutdown();
    std::string failureReason();
    bool performanceSupported() const { return hostPerformance; }
    bool isUDP()const{return udp!=nullptr;}
    arcsec::udp::Statistics datagramStatistics();
private:
    bool receive(void*, size_t);
    bool receiveControl(std::vector<unsigned char>&,uint32_t* bodyReadUs=nullptr);
    SOCKET socket = INVALID_SOCKET;
    bool hostPerformance = false;
    std::unique_ptr<TlsChannel> tls;
    std::unique_ptr<DatagramLink> udp;
    std::mutex sendMutex;
    std::thread controlThread;
};
