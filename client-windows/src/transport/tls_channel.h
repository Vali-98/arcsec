#pragma once
#include <winsock2.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#include <span>
#include <string>
#include <vector>
class TlsChannel {
public:
    explicit TlsChannel(SOCKET value) : socket(value) {}
    ~TlsChannel();
    void handshake(const std::wstring& host);
    std::string fingerprint() const;
    bool send(std::span<const unsigned char>);
    bool receive(void*,size_t);
private:
    bool readEncrypted();
    bool sendRaw(std::span<const unsigned char>);
    SOCKET socket;
    CredHandle credentials{};
    CtxtHandle context{};
    bool hasCredentials=false, hasContext=false;
    SecPkgContext_StreamSizes sizes{};
    std::vector<unsigned char> encrypted, plain;
    size_t plainOffset=0;
};
