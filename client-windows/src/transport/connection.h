#pragma once
#include <winsock2.h>
#include <cstdint>
#include <span>
#include <vector>
#include <memory>
#include <array>
#include <stdexcept>
struct ConnectionOptions {
    std::wstring host=L"127.0.0.1";
    unsigned port=47990;
    std::string fingerprint;
    std::array<unsigned char,32> token{};
    std::string pairingCode;
    unsigned role=0; // 0 streaming, 1 shared-folder RPC
};
class PairingRequired : public std::runtime_error {
public:
    explicit PairingRequired(std::string value):std::runtime_error("Verify the host fingerprint and pair this device"),fingerprint(std::move(value)){}
    std::string fingerprint;
};
class TlsChannel;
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
    bool performanceSupported() const { return hostPerformance; }
private:
    bool receive(void*, size_t);
    SOCKET socket = INVALID_SOCKET;
    bool hostPerformance = false;
    std::unique_ptr<TlsChannel> tls;
};
