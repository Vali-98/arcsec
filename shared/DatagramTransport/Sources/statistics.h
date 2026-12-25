#pragma once
#include <cstddef>
#include <cstdint>
#include <array>
namespace arcsec::udp {
struct Statistics {
    uint64_t sentBytes=0,receivedBytes=0,sentPackets=0,receivedPackets=0,retransmitted=0,expired=0,invalid=0;
    uint32_t rttUs=0,minimumRttUs=0,targetMbps=0;
    size_t pendingBytes=0;
    std::array<uint64_t,4> sentPayload{},receivedPayload{};
    uint64_t sentDataHeaders=0,receivedDataHeaders=0,sentControlBytes=0,receivedControlBytes=0;
    uint64_t retransmittedBytes=0,duplicatePayloadBytes=0;
};
}
