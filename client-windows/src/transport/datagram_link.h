#pragma once
#include "endpoint.h"
#include <deque>

class DatagramLink
{
  public:
    DatagramLink(std::string peer, const std::string &offer, unsigned bitrate);
    bool receive(std::vector<unsigned char> &, uint32_t *assemblyUs);
    bool sendInput(std::span<const unsigned char>);
    void injectControl(std::vector<unsigned char>);
    void shutdown(std::string reason={});
    std::string error(){return endpoint->error();}
    arcsec::udp::Statistics statistics()
    {
        return endpoint->statistics();
    }

  private:
    std::unique_ptr<arcsec::udp::Endpoint> endpoint;
    std::deque<std::vector<unsigned char>> framed;
    uint32_t lastAssemblyUs = 0;
    uint64_t lastKeyframeRequest = 0;
};
