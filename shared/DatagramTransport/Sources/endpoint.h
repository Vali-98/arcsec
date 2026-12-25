#pragma once
#include "core.h"
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace arcsec::udp
{
class Endpoint
{
  public:
    Endpoint(std::string peer, uint16_t port, SessionId, bool server, unsigned maximumMbps);
    ~Endpoint();
    Endpoint(const Endpoint &) = delete;
    Endpoint &operator=(const Endpoint &) = delete;
    bool waitReady(unsigned milliseconds);
    bool ready();
    bool failed();
    bool canSendVideo();
    bool send(Channel, uint8_t, std::span<const uint8_t>);
    int receive(Message &, unsigned milliseconds);
    void inject(std::vector<uint8_t>);
    void shutdown(std::string reason={});
    void setBitrate(unsigned);
    Statistics statistics();
    uint16_t port() const;
    std::string error();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace arcsec::udp
