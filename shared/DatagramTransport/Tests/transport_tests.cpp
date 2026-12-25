#include "core.h"
#include "endpoint.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <string>

using namespace arcsec::udp;
void require(bool ok, const char *text)
{
    if (!ok)
        throw std::runtime_error(text);
}
struct Network
{
    struct Flight
    {
        bool toServer;
        uint64_t at;
        std::vector<uint8_t> bytes;
    };
    uint64_t clock = 0, delay = 1000, downstreamKbps = 0, nextDownstream = 0;
    std::deque<Flight> flights;
    uint64_t hostOffset = 0, clientOffset = 0;
    std::vector<Message> hostMessages, clientMessages;
    std::function<bool(bool, const Packet &)> lose;
    std::function<uint64_t(bool, const Packet &)> extraDelay;
    SessionId id{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    Core host{id, true, 15, [this](auto bytes) { emit(false, std::move(bytes)); },
              [this](auto message) { hostMessages.push_back(std::move(message)); }};
    Core client{id, false, 15, [this](auto bytes) { emit(true, std::move(bytes)); },
                [this](auto message) { clientMessages.push_back(std::move(message)); }};
    void emit(bool toServer, std::vector<uint8_t> bytes)
    {
        Packet packet;
        require(decode(bytes, packet), "Core emitted an invalid packet");
        if (lose && lose(toServer, packet))
            return;
        auto extra = extraDelay ? extraDelay(toServer, packet) : 0;
        auto arrival = clock + delay + extra;
        if (!toServer && downstreamKbps)
        {
            nextDownstream =
                std::max(clock, nextDownstream) + (bytes.size() * 8000 + downstreamKbps - 1) / downstreamKbps;
            arrival = nextDownstream + delay + extra;
        }
        flights.push_back({toServer, arrival, std::move(bytes)});
    }
    void advance(uint64_t duration)
    {
        for (auto until = clock + duration; clock < until; clock += 1000)
        {
            host.tick(clock + hostOffset);
            client.tick(clock + clientOffset);
            for (size_t count = flights.size(); count; --count)
            {
                auto flight = std::move(flights.front());
                flights.pop_front();
                if (flight.at > clock)
                {
                    flights.push_back(std::move(flight));
                    continue;
                }
                auto &target = flight.toServer ? host : client;
                target.receive(flight.bytes, clock + (flight.toServer ? hostOffset : clientOffset));
            }
        }
    }
    Network(uint64_t hostClock = 0, uint64_t clientClock = 0)
        : hostOffset(hostClock), clientOffset(clientClock)
    {
        advance(10'000);
        require(host.ready() && client.ready(), "UDP handshake failed");
    }
};
void packetChecks()
{
    Packet packet;
    packet.session[0] = 19;
    packet.message = 42;
    packet.sequence = 65537;
    packet.total = 3;
    packet.fragments = 1;
    std::vector<uint8_t> body{3, 2, 1};
    packet.payload = body;
    auto bytes = encode(packet);
    Packet parsed;
    require(decode(bytes, parsed) && parsed.message == 42 && parsed.sequence == 65537 &&
                parsed.payload[0] == 3,
            "Wire roundtrip changed fields");
    auto invalid = bytes;
    invalid.pop_back();
    require(!decode(invalid, parsed), "Truncation accepted");
    invalid = bytes;
    invalid[4] = 2;
    require(!decode(invalid, parsed), "Unknown version accepted");
    invalid = bytes;
    invalid[35] = 0;
    require(!decode(invalid, parsed), "Zero fragments accepted");
    invalid = bytes;
    invalid[7] = 128;
    require(!decode(invalid, parsed), "Unknown flags accepted");
    require(newer(0, UINT32_MAX) && !newer(UINT32_MAX, 0) && !newer(12, 12),
            "Sequence wrap comparison failed");
    std::mt19937 random(0x41524355);
    for (unsigned n = 0; n < 25'000; ++n)
    {
        auto fuzz = bytes;
        if (n % 3 == 0)
            fuzz.resize(random() % 1600);
        for (unsigned j = 0; j < 1 + n % 8; ++j)
            if (!fuzz.empty())
                fuzz[random() % fuzz.size()] = static_cast<uint8_t>(random());
        if (decode(fuzz, parsed))
        {
            auto again = encode(parsed);
            Packet roundtrip;
            require(decode(again, roundtrip) && again == fuzz, "Accepted packet is not canonical");
        }
    }
}
void recoveryChecks()
{
    Network net;
    bool dropped = false;
    net.lose = [&](bool toServer, const Packet &packet) {
        if (!toServer && packet.kind == Kind::data && packet.fragment == 2 && !dropped)
        {
            dropped = true;
            return true;
        }
        return false;
    };
    net.extraDelay = [](bool, const Packet &packet) {
        return packet.kind == Kind::data && packet.fragment == 4 ? uint64_t(3000) : 0;
    };
    std::vector<uint8_t> picture(22'000);
    for (size_t n = 0; n < picture.size(); ++n)
        picture[n] = static_cast<uint8_t>(n);
    require(net.host.send(Channel::video, keyframe, picture, net.clock), "Video enqueue failed");
    net.advance(60'000);
    require(dropped && net.clientMessages.size() == 1 && net.clientMessages[0].bytes == picture,
            "Lost fragment did not recover intact");
    require(net.host.statistics().retransmitted > 0 && net.host.statistics().pendingBytes == 0,
            "Recovery accounting failed");
    // Repeat valid packets after completion: no duplicated delivery.
    Packet duplicate;
    duplicate.session = net.id;
    duplicate.sequence = 1;
    duplicate.message = 1;
    duplicate.fragments = 1;
    duplicate.total = 1;
    uint8_t value = 7;
    duplicate.payload = {&value, 1};
    auto bytes = encode(duplicate);
    net.client.receive(bytes, net.clock);
    require(net.clientMessages.size() == 1, "Duplicate frame was delivered again");
}
void inputChecks()
{
    Network net;
    unsigned dropped = 0;
    net.lose = [&](bool toServer, const Packet &packet) {
        if (toServer && packet.kind == Kind::data && packet.channel == Channel::input &&
            packet.message % 11 == 0 && dropped < 5)
        {
            ++dropped;
            return true;
        }
        return false;
    };
    net.extraDelay = [](bool toServer, const Packet &packet) {
        return toServer && packet.kind == Kind::data && packet.message % 3 == 0 ? uint64_t(4000) : 0;
    };
    for (unsigned i = 0; i < 100; ++i)
    {
        std::array<uint8_t, 24> bytes{};
        bytes[0] = static_cast<uint8_t>(i);
        require(net.client.send(Channel::input, 0, bytes, net.clock),
                "Input queue rejected bounded workload");
    }
    net.advance(300'000);
    require(net.hostMessages.size() == 100, "Reliable input was lost or duplicated");
    for (unsigned i = 0; i < 100; ++i)
        require(net.hostMessages[i].bytes[0] == i, "Input order changed");
    net.lose = [](bool toServer, const Packet &packet) { return toServer && packet.kind == Kind::data; };
    std::array<uint8_t, 24> bytes{};
    net.client.send(Channel::input, 0, bytes, net.clock);
    net.advance(1'100'000);
    require(net.client.failed(), "Unrecoverable input did not fail the session");
}
void deadlineChecks()
{
    Network net;
    net.lose = [](bool toServer, const Packet &packet) {
        return !toServer && packet.kind == Kind::data && packet.channel == Channel::video &&
               packet.message == 1;
    };
    std::vector<uint8_t> bytes(4000, 3);
    net.host.send(Channel::video, keyframe, bytes, net.clock);
    net.host.send(Channel::video, 0, bytes, net.clock);
    net.advance(300'000);
    require(std::any_of(net.clientMessages.begin(), net.clientMessages.end(),
                        [](const auto &message) { return message.channel == Channel::local; }),
            "Missing reference did not request recovery");
    require(net.host.statistics().expired > 0 && net.host.statistics().pendingBytes == 0,
            "Expired media stayed queued");
    require(net.host.send(Channel::video, keyframe, bytes, net.clock), "Recovery keyframe enqueue failed");
    net.advance(40'000);
    require(net.clientMessages.back().channel == Channel::video && net.clientMessages.back().bytes == bytes,
            "Fresh keyframe did not recover video");
}
void boundsChecks()
{
    Network net;
    std::vector<uint8_t> bytes(100, 1);
    require(net.host.send(Channel::video, 0, bytes, net.clock) &&
                net.host.send(Channel::video, 0, bytes, net.clock) &&
                net.host.send(Channel::video, 0, bytes, net.clock),
            "Video window too small");
    require(!net.host.send(Channel::video, 0, bytes, net.clock), "Video queue is unbounded");
    net.advance(30'000);
    require(net.host.canSendVideo(), "Acknowledged video did not release capacity");
    // Protocol buffers are bounded even when whole messages arrive far ahead.
    Packet packet;
    packet.session = net.id;
    packet.channel = Channel::input;
    packet.message = 5000;
    packet.sequence = 123;
    packet.total = 24;
    packet.fragments = 1;
    std::array<uint8_t, 24> data{};
    packet.payload = data;
    net.host.receive(encode(packet), net.clock);
    require(net.host.statistics().invalid > 0, "Oversized receive window accepted");
    net.lose = [](bool, const Packet &) { return true; };
    net.advance(3'100'000);
    require(net.host.failed() && net.client.failed(), "Silent UDP peer did not fail out");
}
void adaptationChecks()
{
    Network net;
    net.downstreamKbps = 50'000;
    unsigned minimum = 15;
    uint64_t nextFrame = net.clock;
    bool recovery = false;
    size_t seenClient = 0, seenHost = 0;
    for (unsigned step = 0; step < 12'000; ++step)
    {
        if (step == 1000)
            net.downstreamKbps = 7000;
        if (step == 9000)
            net.downstreamKbps = 50'000;
        if (net.clock >= nextFrame && net.host.canSendVideo())
        {
            auto rate = net.host.statistics().targetMbps;
            std::vector<uint8_t> frame(rate * 1'000'000 / 8 / 60, 9);
            net.host.send(Channel::video, recovery || step % 60 == 0 ? keyframe : 0, frame, net.clock);
            recovery = false;
            nextFrame = net.clock + 16'667;
        }
        net.advance(1000);
        for (; seenClient < net.clientMessages.size(); ++seenClient)
            if (net.clientMessages[seenClient].channel == Channel::local)
                recovery = true;
        for (; seenHost < net.hostMessages.size(); ++seenHost)
            if (net.hostMessages[seenHost].channel == Channel::local)
                recovery = true;
        minimum = std::min(minimum, net.host.statistics().targetMbps);
        require(net.host.statistics().pendingBytes <= 12 * 1024 * 1024,
                "Bandwidth reduction grew an unbounded queue");
        require(!net.host.failed() && !net.client.failed(), "Recoverable congestion killed the session");
    }
    require(minimum < 15 && net.host.statistics().targetMbps > minimum,
            "Bitrate feedback did not reduce and cautiously recover");
}
void lowLoadChecks()
{
    Network net;
    std::vector<uint8_t> frame(1500,3);
    for(unsigned step=0;step<5000;++step){
        if(step==1000)net.delay=8000;
        if(step%17==0&&net.host.canSendVideo())net.host.send(Channel::video,step%102==0?keyframe:0,frame,net.clock);
        net.advance(1000);
    }
    require(net.host.statistics().targetMbps==15,"Low-bandwidth scene lost quality due to RTT variation alone");
}
void mixedMediaJitterChecks()
{
    Network net;
    net.extraDelay=[](bool toServer,const Packet& packet){
        // ACK scheduling and audio bursts must not look like video congestion.
        return toServer && packet.kind==Kind::ack ? uint64_t((packet.time/1000%3)*8000):0;
    };
    for(unsigned step=0;step<6000;++step){
        if(step%11==0 && net.host.canSendVideo()){
            std::vector<uint8_t> frame(20'000,7);
            net.host.send(Channel::video,step%99==0?keyframe:0,frame,net.clock);
        }
        if(step%100==0){
            std::vector<uint8_t> audio(38'400,8);
            require(net.host.send(Channel::audio,0,audio,net.clock),"Audio burst rejected");
        }
        net.advance(1000);
    }
    require(net.host.statistics().targetMbps==15,"Lossless mixed media and ACK jitter collapsed video bitrate");
    require(!net.host.failed()&&!net.client.failed(),"Lossless mixed media failed the session");
}
void pacingChecks()
{
    Network net;
    net.host.setBitrate(10);
    auto before=net.host.statistics().sentBytes;
    std::vector<uint8_t> picture(100'000,21);
    require(net.host.send(Channel::video,keyframe,picture,net.clock),"Paced picture enqueue failed");
    net.advance(1000);
    require(net.host.statistics().sentBytes-before<=16*datagramSize,"Video exceeded its burst allowance");
    std::array<uint8_t,24> input{};
    require(net.host.send(Channel::input,0,input,net.clock),"Priority input enqueue failed");
    net.advance(20'000);
    require(std::any_of(net.clientMessages.begin(),net.clientMessages.end(),[](const auto& message){return message.channel==Channel::input;}),"Video pacing blocked input");
    require(net.host.statistics().sentBytes-before<=16*datagramSize+17*21'000/8+1000,"Video exceeded its paced byte budget");
    net.advance(50'000);
    require(std::any_of(net.clientMessages.begin(),net.clientMessages.end(),[&](const auto& message){return message.channel==Channel::video&&message.bytes==picture;}),"Paced picture missed its deadline");
}
void accountingChecks()
{
    Network net;
    std::vector<uint8_t> picture(4000,42);
    require(net.host.send(Channel::video,keyframe,picture,net.clock),"Accounting picture enqueue failed");
    net.lose=[](bool toServer,const Packet& packet){return toServer&&packet.kind==Kind::ack;};
    net.advance(40'000);
    net.lose={};net.advance(30'000);
    for(const auto* core:{&net.host,&net.client}){
        const auto& stats=core->statistics();
        uint64_t sent=stats.sentDataHeaders+stats.sentControlBytes+stats.retransmittedBytes;
        uint64_t received=stats.receivedDataHeaders+stats.receivedControlBytes+stats.duplicatePayloadBytes;
        for(unsigned i=0;i<4;++i){sent+=stats.sentPayload[i];received+=stats.receivedPayload[i];}
        require(sent==stats.sentBytes && received==stats.receivedBytes,"Traffic categories do not sum to total bytes");
    }
    require(net.host.statistics().retransmittedBytes>0 && net.client.statistics().duplicatePayloadBytes>0,"Repair traffic was not accounted");
    require(net.client.statistics().receivedPayload[0]==picture.size(),"Duplicate payload inflated first-copy video traffic");
}
void largeKeyframeChecks()
{
    Network net;
    net.host.setBitrate(10);net.delay=5000;
    std::vector<uint8_t> picture(230'000,17),dependent(12'000,18);
    require(net.host.send(Channel::video,keyframe,picture,net.clock),"Large keyframe enqueue failed");
    net.advance(80'000);
    require(!net.host.canSendVideo()&&!net.host.send(Channel::video,0,dependent,net.clock),"Dependent encode allowed during keyframe recovery");
    net.advance(150'000);
    require(net.host.statistics().expired==0&&net.host.canSendVideo(),"Large keyframe expired before paced delivery completed");
    require(net.clientMessages.size()==1&&net.clientMessages[0].bytes==picture,"Large keyframe did not recover intact");
}
void lostAckChecks()
{
    Network net;
    net.lose=[](bool toServer,const Packet& packet){return toServer&&packet.kind==Kind::ack;};
    std::vector<uint8_t> picture(4000,7);
    require(net.host.send(Channel::video,0,picture,net.clock),"ACK-loss picture enqueue failed");
    net.advance(100'000);
    require(net.host.statistics().expired==1&&net.clientMessages.size()==1&&net.clientMessages[0].bytes==picture,"Delivered picture did not survive lost ACKs");
    require(std::none_of(net.hostMessages.begin(),net.hostMessages.end(),[](const auto& message){return message.channel==Channel::local;}),"ACK loss unnecessarily forced a keyframe");
}
void acknowledgementWindowChecks()
{
    Network net;net.delay=5000;
    net.extraDelay=[](bool toServer,const Packet& packet){return toServer&&packet.kind==Kind::ack?uint64_t(30'000):0;};
    std::vector<uint8_t> picture(5000,9);
    for(unsigned i=0;i<6;++i){require(net.host.canSendVideo()&&net.host.send(Channel::video,0,picture,net.clock),"Delayed ACKs blocked already-sent video");net.advance(2000);}
    require(!net.host.canSendVideo(),"Video acknowledgement window is unbounded");
    net.advance(50'000);
    require(net.host.canSendVideo(),"Acknowledged pictures did not release video capacity");
    require(net.clientMessages.size()==6,"ACK delay lost or duplicated a picture");
}
void sustainedMediaChecks()
{
    Network net;net.delay=5000;net.downstreamKbps=50'000;net.host.setBitrate(10);
    std::unordered_set<uint32_t> lost;
    net.lose=[&](bool toServer,const Packet& packet){return !toServer&&packet.kind==Kind::data&&packet.sequence%997==0&&lost.insert(packet.sequence).second;};
    net.extraDelay=[](bool toServer,const Packet& packet){return packet.kind==Kind::ack?uint64_t((packet.time/1000%3)*6000):uint64_t(!toServer&&packet.sequence%13==0?4000:0);};
    unsigned sentInput=0,receivedInput=0,frames=0;bool recovery=true;
    auto collect=[&]{
        for(const auto& message:net.hostMessages){
            if(message.channel==Channel::input){require(message.bytes[0]==uint8_t(receivedInput),"Sustained input reordered or duplicated");++receivedInput;}
            else if(message.channel==Channel::local)recovery=true;
        }
        for(const auto& message:net.clientMessages){if(message.channel==Channel::local)recovery=true;else if(message.channel==Channel::video)++frames;}
        net.hostMessages.clear();net.clientMessages.clear();
    };
    for(unsigned step=0;step<65'000;++step){
        if(step%20==0){std::array<uint8_t,24> input{};input[0]=uint8_t(sentInput++);require(net.client.send(Channel::input,0,input,net.clock),"Sustained input enqueue failed");}
        if(step%10==0){std::vector<uint8_t> audio(3840,4);require(net.host.send(Channel::audio,0,audio,net.clock),"Sustained audio enqueue failed");}
        if(step%17==0&&net.host.canSendVideo()){
            bool key=recovery||step%2006==0;std::vector<uint8_t> picture(key?230'000:12'000,5);
            require(net.host.send(Channel::video,key?keyframe:0,picture,net.clock),"Sustained video enqueue failed");recovery=false;
        }
        net.advance(1000);collect();
        require(!net.host.failed()&&!net.client.failed(),"Sustained mixed-media session disconnected");
    }
    net.advance(250'000);collect();
    require(receivedInput==sentInput,"Sustained input was lost");
    require(frames>65*45,"Recovery starved sustained video delivery");
}
void clockChecks()
{
    for (auto offset : {uint64_t(UINT32_MAX) - 30'000, uint64_t(900'000'000'000)})
    {
        Network net(offset, 777'000);
        std::vector<uint8_t> bytes(4000, 17);
        require(net.host.send(Channel::video, keyframe, bytes, net.clock + net.hostOffset),
                "Clock-offset frame enqueue failed");
        net.advance(30'000);
        require(net.clientMessages.size() == 1 && net.clientMessages.back().bytes == bytes,
                "Clock offset or timestamp wrap expired fresh media");
        net.advance(100'000);
        net.host.send(Channel::video, keyframe, bytes, net.clock + net.hostOffset);
        net.advance(30'000);
        require(net.clientMessages.size() == 2 && net.clientMessages.back().bytes == bytes,
                "Timestamp wrap broke later frames");
    }
    Network late;
    late.extraDelay = [](bool toServer, const Packet &packet) {
        return !toServer && packet.kind == Kind::data ? uint64_t(100'000) : 0;
    };
    late.lose = [](bool, const Packet &packet) { return packet.kind == Kind::abandon; };
    std::vector<uint8_t> bytes(4000, 9);
    late.host.send(Channel::video, 0, bytes, late.clock);
    late.advance(150'000);
    require(std::none_of(late.clientMessages.begin(), late.clientMessages.end(),
                         [](const auto &message) { return message.channel == Channel::video; }),
            "Delayed stale frame was displayed after its sender expired it");
}
void socketChecks()
{
    SessionId id{42, 43, 44};
    Endpoint server("127.0.0.1", 0, id, true, 15);
    Endpoint client("127.0.0.1", server.port(), id, false, 15);
    require(client.waitReady(2000) && server.waitReady(100), "Loopback UDP handshake failed");
    std::array<uint8_t, 24> bytes{};
    bytes[4] = 99;
    require(client.send(Channel::input, 0, bytes), "Loopback input enqueue failed");
    Message message;
    require(server.receive(message, 500) == 1 && message.channel == Channel::input && message.bytes[4] == 99,
            "Loopback message mismatch");
    std::vector<uint8_t> picture(30'000, 21);
    require(server.send(Channel::video, keyframe, picture), "Loopback video enqueue failed");
    require(client.receive(message, 500) == 1 && message.channel == Channel::video &&
                message.bytes == picture,
            "Loopback fragmented video mismatch");
    client.shutdown();
    require(client.receive(message, 0) == -1, "Stopped UDP receive did not unblock");
    require(client.error().empty(),"Normal shutdown was reported as a UDP failure");
}
int main()
{
    try
    {
        packetChecks();
        recoveryChecks();
        inputChecks();
        deadlineChecks();
        boundsChecks();
        adaptationChecks();
        lowLoadChecks();
        mixedMediaJitterChecks();
        pacingChecks();
        accountingChecks();
        largeKeyframeChecks();
        lostAckChecks();
        acknowledgementWindowChecks();
        sustainedMediaChecks();
        clockChecks();
        socketChecks();
        std::puts("PASS: UDP framing, mutation corpus, loss/reorder recovery, ordered input, deadlines, "
                  "bounds, bitrate adaptation, clocks, and real sockets");
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
