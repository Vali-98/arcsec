#pragma once
#include "packet.h"
#include "statistics.h"
#include <deque>
#include <functional>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace arcsec::udp
{
struct Message
{
    Channel channel;
    uint8_t flags = 0;
    std::vector<uint8_t> bytes;
    uint32_t assemblyUs = 0;
};
class Core
{
  public:
    using Emit = std::function<void(std::vector<uint8_t>)>;
    using Deliver = std::function<void(Message)>;
    Core(SessionId, bool server, unsigned maximumMbps, Emit, Deliver);
    bool send(Channel, uint8_t, std::span<const uint8_t>, uint64_t now);
    void receive(std::span<const uint8_t>, uint64_t now);
    void tick(uint64_t now);
    bool canSendVideo() const;
    void setBitrate(unsigned value);
    bool ready() const
    {
        return connected;
    }
    bool failed() const
    {
        return broken;
    }
    const char* error() const {return failure;}
    const Statistics &statistics() const
    {
        return stats;
    }

  private:
    struct Outgoing
    {
        Channel channel;
        uint8_t flags;
        uint32_t id;
        uint64_t created;
        std::vector<uint8_t> bytes;
        size_t next = 0, remaining = 0;
    };
    struct Outstanding
    {
        std::vector<uint8_t> bytes;
        Channel channel;
        uint32_t message;
        uint64_t first, last;
        unsigned retries = 0;
        unsigned gapReports = 0;
    };
    struct Incoming
    {
        Channel channel;
        uint8_t flags;
        uint32_t id;
        uint64_t created;
        size_t remaining;
        std::vector<uint8_t> bytes;
        std::vector<bool> received;
    };
    void emit(Packet);
    void acknowledge(uint64_t);
    void flush(uint64_t);
    void deliverCompleted();
    void videoGap(uint32_t);
    void expire(Channel, uint32_t);
    void control(Kind, uint32_t = 0);
    void sampleClock(const Packet &, uint64_t);
    bool takeCredit(size_t bytes,uint64_t now);
    SessionId session;
    bool server, connected = false, broken = false, started = false, waitingForKey = false;
    const char* failure="UDP stream stopped";
    uint64_t lastRecovery=0;
    unsigned ceiling;
    Emit output;
    Deliver delivery;
    Statistics stats;
    uint32_t sequence = 1;
    std::array<uint32_t, 4> nextMessage{1, 1, 1, 1}, expected{1, 1, 1, 1};
    std::deque<Outgoing> pending;
    std::unordered_map<uint32_t, Outstanding> outstanding;
    std::map<std::pair<uint8_t, uint32_t>, Incoming> incoming;
    std::unordered_set<uint32_t> seen;
    std::deque<uint32_t> seenOrder;
    std::vector<uint32_t> acknowledgements;
    uint64_t begun = 0, lastReceived = 0, lastHello = 0, lastPing = 0, lastAck = 0, lastPace = 0,
             lastAdapt = 0, stableSince = 0;
    uint64_t sentCheckpoint = 0, retryCheckpoint = 0, byteCheckpoint = 0;
    unsigned pressureIntervals = 0;
    uint64_t pacingAt=0,pacingBits=16*datagramSize*8;
    size_t incomingBytes = 0;
    uint64_t currentTime = 0;
    uint32_t clockBestRtt = 0;
    uint32_t rttVariation = 0;
    int32_t remoteClockOffset = 0;
    bool clockKnown = false;
};
} // namespace arcsec::udp
