#include "core.h"
#include <algorithm>
#include <limits>
#include <bit>
#include <cstdio>

namespace arcsec::udp
{
namespace
{
unsigned index(Channel value)
{
    return static_cast<unsigned>(value) - 1;
}
uint64_t lifetime(Channel channel,uint8_t flags=0)
{
    return channel == Channel::video ? ((flags&keyframe)?250'000:70'000) : channel == Channel::audio ? 45'000 : 1'000'000;
}
unsigned priority(Channel channel)
{
    return channel == Channel::input ? 0 : channel == Channel::audio ? 1 : channel == Channel::cursor ? 2 : 3;
}
} // namespace
Core::Core(SessionId id, bool listening, unsigned maximumMbps, Emit emit, Deliver deliver)
    : session(id), server(listening), ceiling(std::clamp(maximumMbps, 2u, 100u)), output(std::move(emit)),
      delivery(std::move(deliver))
{
    stats.targetMbps = ceiling;
    acknowledgements.reserve(64);
}
void Core::setBitrate(unsigned value)
{
    ceiling = std::clamp(value, 2u, 100u);
    stats.targetMbps = ceiling;
    stableSince = 0;
}
bool Core::takeCredit(size_t bytes,uint64_t now)
{
    constexpr uint64_t burst=16*datagramSize*8;
    // Allow PCM audio and protocol overhead above the selected video ceiling.
    auto rate=(stats.targetMbps+4)*5/4;
    auto elapsed=now>=pacingAt ? std::min(now-pacingAt,uint64_t(1'000'000)):0;
    pacingBits=std::min(burst,pacingBits+elapsed*rate);
    pacingAt=now;
    if(pacingBits<bytes*8)return false;
    pacingBits-=bytes*8;return true;
}
bool Core::canSendVideo() const
{
    if(!connected||broken||stats.pendingBytes>=8*1024*1024)return false;
    unsigned flight=0,unsent=0;
    for(const auto& item:pending)if(item.channel==Channel::video){
        if(item.flags&keyframe)return false;
        ++flight;
        if(item.next<(item.bytes.size()+fragmentSize-1)/fragmentSize)++unsent;
    }
    // Sent pictures may already be displayed while their ACK is delayed.
    // Bound that bookkeeping separately from the actual send backlog.
    return flight<6&&unsent<3;
}
bool Core::send(Channel channel, uint8_t flags, std::span<const uint8_t> bytes, uint64_t now)
{
    if (!connected || broken || index(channel) >= 4 || bytes.empty() || bytes.size() > maximumMessage ||
        (flags & ~keyframe) || (channel != Channel::video && flags))
        return false;
    if (channel == Channel::video && !canSendVideo())
        return false;
    if (pending.size() >= 256 || stats.pendingBytes + bytes.size() > 12 * 1024 * 1024)
        return false;
    if (channel == Channel::input && bytes.size() != 24)
        return false;
    auto fragments = (bytes.size() + fragmentSize - 1) / fragmentSize;
    pending.push_back(
        {channel, flags, nextMessage[index(channel)]++, now, {bytes.begin(), bytes.end()}, 0, fragments});
    stats.pendingBytes += bytes.size();
    return true;
}
void Core::emit(Packet packet)
{
    packet.session = session;
    packet.time = static_cast<uint32_t>(currentTime);
    auto bytes = encode(packet);
    stats.sentBytes += bytes.size();
    stats.sentControlBytes += bytes.size();
    ++stats.sentPackets;
    output(std::move(bytes));
}
void Core::control(Kind kind, uint32_t value)
{
    Packet packet;
    packet.kind = kind;
    packet.message = value;
    emit(packet);
}
void Core::sampleClock(const Packet &packet, uint64_t now)
{
    uint32_t roundtrip = static_cast<uint32_t>(now) - packet.message;
    if (roundtrip > 3'000'000)
        return;
    if (!clockKnown || roundtrip <= clockBestRtt)
    {
        remoteClockOffset = std::bit_cast<int32_t>(packet.time - (packet.message + roundtrip / 2));
        clockBestRtt = roundtrip;
        clockKnown = true;
    }
}
void Core::acknowledge(uint64_t now)
{
    if (acknowledgements.empty())
        return;
    std::vector<uint8_t> bytes;
    bytes.reserve(acknowledgements.size() * 4);
    for (auto value : acknowledgements)
        write32(bytes, value);
    Packet packet;
    packet.kind = Kind::ack;
    packet.total = static_cast<uint32_t>(bytes.size());
    packet.payload = bytes;
    emit(packet);
    acknowledgements.clear();
    lastAck = now;
}
void Core::expire(Channel channel, uint32_t id)
{
    auto found = std::find_if(pending.begin(), pending.end(),
                              [&](const auto &item) { return item.channel == channel && item.id == id; });
    if (found == pending.end())
        return;
    stats.pendingBytes -= found->bytes.size();
    pending.erase(found);
    for (auto it = outstanding.begin(); it != outstanding.end();)
        if (it->second.channel == channel && it->second.message == id)
            it = outstanding.erase(it);
        else
            ++it;
    ++stats.expired;
    Packet packet;
    packet.kind = Kind::abandon;
    packet.channel = channel;
    packet.message = id;
    emit(packet);
    // Missing ACKs do not establish that the receiver missed the picture.
    // ABANDON or the receive deadline requests an IDR only for a real gap.
}
void Core::videoGap(uint32_t id)
{
    if (newer(expected[0], id))
        return;
    if (!waitingForKey)
    {
        waitingForKey = true;
        lastRecovery=currentTime;
        delivery({Channel::local, 0, {1}});
    }
    if (!newer(expected[0], id))
        expected[0] = id + 1;
    for (auto it = incoming.begin(); it != incoming.end();)
    {
        if (it->second.channel == Channel::video &&
            (!(it->second.flags & keyframe) || newer(expected[0], it->second.id)))
        {
            incomingBytes -= it->second.bytes.size();
            it = incoming.erase(it);
        }
        else
            ++it;
    }
}
void Core::receive(std::span<const uint8_t> bytes, uint64_t now)
{
    currentTime = now;
    Packet packet;
    if (!decode(bytes, packet) || packet.session != session)
    {
        ++stats.invalid;
        return;
    }
    stats.receivedBytes += bytes.size();
    ++stats.receivedPackets;
    if(packet.kind!=Kind::data)stats.receivedControlBytes+=bytes.size();
    else stats.receivedDataHeaders+=headerSize;
    if (server && packet.kind == Kind::hello)
    {
        connected = true;
        lastReceived = now;
        control(Kind::welcome, packet.time);
        return;
    }
    if (!server && packet.kind == Kind::welcome)
    {
        connected = true;
        lastReceived = now;
        sampleClock(packet, now);
        return;
    }
    if (!connected || broken)
        return;
    lastReceived = now;
    if (packet.kind == Kind::ping)
    {
        control(Kind::pong, packet.time);
        return;
    }
    if (packet.kind == Kind::pong)
    {
        sampleClock(packet, now);
        return;
    }
    if (packet.kind == Kind::ack)
    {
        bool any = false;
        uint32_t highest = 0;
        for (size_t offset = 0; offset < packet.payload.size(); offset += 4)
        {
            auto value = read32(packet.payload, offset);
            auto found = outstanding.find(value);
            if (found == outstanding.end())
                continue;
            auto item = std::move(found->second);
            outstanding.erase(found);
            if (!any || newer(value, highest))
                highest = value;
            any = true;
            if (!item.retries)
            {
                auto sample = static_cast<uint32_t>(std::min(uint64_t(UINT32_MAX), now - item.first));
                if(stats.rttUs){
                    auto difference=stats.rttUs>sample?stats.rttUs-sample:sample-stats.rttUs;
                    rttVariation=(rttVariation*3+difference)/4;
                    stats.rttUs=(stats.rttUs*7+sample)/8;
                }else{stats.rttUs=sample;rttVariation=sample/2;}
                if (!stats.minimumRttUs || sample < stats.minimumRttUs)
                    stats.minimumRttUs = sample;
            }
            auto message = std::find_if(pending.begin(), pending.end(), [&](const auto &entry) {
                return entry.channel == item.channel && entry.id == item.message;
            });
            if (message != pending.end() && --message->remaining == 0)
            {
                stats.pendingBytes -= message->bytes.size();
                pending.erase(message);
            }
        }
        unsigned repairs = 0;
        if (any)
            for (auto &[number, item] : outstanding)
            {
                if (repairs >= 16)
                    break;
                if (newer(highest, number))
                    ++item.gapReports;
                if (item.gapReports >= 3 && now - item.last >= std::max(10'000u,stats.rttUs+rttVariation*2) &&
                    !item.retries && (item.channel==Channel::input||takeCredit(item.bytes.size(),now)))
                {
                    output(item.bytes);
                    stats.sentBytes += item.bytes.size();
                    ++stats.sentPackets;
                    ++stats.retransmitted;
                    stats.retransmittedBytes+=item.bytes.size();
                    ++item.retries;
                    item.last = now;
                    ++repairs;
                }
            }
        return;
    }
    if (packet.kind == Kind::abandon)
    {
        if (packet.channel == Channel::video)
            videoGap(packet.message);
        else if (packet.channel == Channel::audio)
        {
            auto key = std::make_pair(static_cast<uint8_t>(packet.channel), packet.message);
            auto it = incoming.find(key);
            if (it != incoming.end())
            {
                incomingBytes -= it->second.bytes.size();
                incoming.erase(it);
            }
        }
        return;
    }
    if (packet.kind != Kind::data)
        return;
    acknowledgements.push_back(packet.sequence);
    if (acknowledgements.size() >= 64 || packet.channel == Channel::input)
        acknowledge(now);
    if (!seen.insert(packet.sequence).second)
    {
        stats.duplicatePayloadBytes+=packet.payload.size();
        return;
    }
    stats.receivedPayload[index(packet.channel)]+=packet.payload.size();
    seenOrder.push_back(packet.sequence);
    if (seenOrder.size() > 8192)
    {
        seen.erase(seenOrder.front());
        seenOrder.pop_front();
    }
    auto channel = index(packet.channel);
    if (newer(expected[channel], packet.message))
        return;
    if (clockKnown && (packet.channel == Channel::video || packet.channel == Channel::audio))
    {
        auto localCreated = packet.time - static_cast<uint32_t>(remoteClockOffset);
        int32_t age = std::bit_cast<int32_t>(static_cast<uint32_t>(now) - localCreated);
        if (age > static_cast<int32_t>(lifetime(packet.channel,packet.flags)))
        {
            if (packet.channel == Channel::video)
                videoGap(packet.message);
            return;
        }
    }
    if (packet.message - expected[channel] > 4096)
    {
        ++stats.invalid;
        return;
    }
    if (packet.channel == Channel::video && waitingForKey && !(packet.flags & keyframe))
        return;
    if (packet.channel == Channel::video && (packet.flags & keyframe) &&
        (waitingForKey || newer(packet.message, expected[0])))
    {
        expected[0] = packet.message;
        for (auto it = incoming.begin(); it != incoming.end();)
        {
            if (it->second.channel == Channel::video && newer(packet.message, it->second.id))
            {
                incomingBytes -= it->second.bytes.size();
                it = incoming.erase(it);
            }
            else
                ++it;
        }
    }
    auto key = std::make_pair(static_cast<uint8_t>(packet.channel), packet.message);
    auto found = incoming.find(key);
    if (found == incoming.end())
    {
        if (incoming.size() >= 128 || incomingBytes + packet.total > 12 * 1024 * 1024)
        {
            ++stats.invalid;
            return;
        }
        Incoming item{packet.channel,
                      packet.flags,
                      packet.message,
                      now,
                      packet.fragments,
                      std::vector<uint8_t>(packet.total),
                      std::vector<bool>(packet.fragments)};
        incomingBytes += item.bytes.size();
        found = incoming.emplace(key, std::move(item)).first;
    }
    auto &item = found->second;
    if (item.bytes.size() != packet.total || item.received.size() != packet.fragments ||
        item.flags != packet.flags)
    {
        ++stats.invalid;
        return;
    }
    if (!item.received[packet.fragment])
    {
        std::copy(packet.payload.begin(), packet.payload.end(),
                  item.bytes.begin() + size_t(packet.fragment) * fragmentSize);
        item.received[packet.fragment] = true;
        --item.remaining;
    }
    if (!item.remaining && (packet.channel == Channel::audio || packet.channel == Channel::cursor))
    {
        expected[channel] = packet.message + 1;
        delivery({item.channel, item.flags, std::move(item.bytes),
                  static_cast<uint32_t>(std::min(uint64_t(UINT32_MAX), now - item.created))});
        incomingBytes -= packet.total;
        incoming.erase(found);
        for (auto it = incoming.begin(); it != incoming.end();)
        {
            if (it->second.channel == packet.channel && newer(expected[channel], it->second.id))
            {
                incomingBytes -= it->second.bytes.size();
                it = incoming.erase(it);
            }
            else
                ++it;
        }
    }
    else
        deliverCompleted();
}
void Core::deliverCompleted()
{
    for (auto channel : {Channel::input, Channel::video})
    {
        for (;;)
        {
            auto key = std::make_pair(static_cast<uint8_t>(channel), expected[index(channel)]);
            auto found = incoming.find(key);
            if (found == incoming.end() || found->second.remaining)
                break;
            auto item = std::move(found->second);
            incoming.erase(found);
            incomingBytes -= item.bytes.size();
            ++expected[index(channel)];
            if (channel == Channel::video && (item.flags & keyframe))
                waitingForKey = false;
            delivery({channel, item.flags, std::move(item.bytes),
                      static_cast<uint32_t>(std::min(uint64_t(UINT32_MAX), lastReceived - item.created))});
        }
    }
}
void Core::flush(uint64_t now)
{
    if (lastPace && now - lastPace < 1000)
        return;
    lastPace = now;
    unsigned budget = 16;
    for (unsigned order = 0; order < 4 && budget; ++order)
        for (auto &item : pending)
        {
            if (priority(item.channel) != order)
                continue;
            auto fragments = (item.bytes.size() + fragmentSize - 1) / fragmentSize;
            while (item.next < fragments && outstanding.size() < 1024 && budget)
            {
                auto offset = item.next * fragmentSize;
                auto length = std::min(fragmentSize, item.bytes.size() - offset);
                if(item.channel!=Channel::input && !takeCredit(length+headerSize,now))break;
                Packet packet;
                packet.channel = item.channel;
                packet.flags = item.flags;
                packet.sequence = sequence++;
                packet.message = item.id;
                packet.fragment = static_cast<uint16_t>(item.next++);
                packet.fragments = static_cast<uint16_t>(fragments);
                packet.total = static_cast<uint32_t>(item.bytes.size());
                packet.session = session;
                packet.payload = std::span(item.bytes).subspan(offset, length);
                packet.time = static_cast<uint32_t>(item.created);
                auto bytes = encode(packet);
                outstanding.emplace(packet.sequence, Outstanding{bytes, item.channel, item.id, now, now});
                stats.sentBytes += bytes.size();
                ++stats.sentPackets;
                stats.sentDataHeaders+=headerSize;
                stats.sentPayload[index(item.channel)]+=length;
                output(std::move(bytes));
                --budget;
            }
        }
}
void Core::tick(uint64_t now)
{
    currentTime = now;
    if (broken)
        return;
    if (!started)
    {
        started = true;
        begun = lastReceived = lastAdapt = stableSince = now;
    }
    if (!connected)
    {
        if (!server)
        {
            if (!lastHello || now - lastHello >= 100'000)
            {
                control(Kind::hello);
                lastHello = now;
            }
            if (now - begun >= 2'000'000){failure="UDP handshake timed out";
                broken = true;
            }
        }
        return;
    }
    if (now - lastReceived > 3'000'000)
    {
        failure="UDP peer timed out";
        broken = true;
        return;
    }
    if (!lastPing || now - lastPing >= 250'000)
    {
        control(Kind::ping);
        lastPing = now;
    }
    if (!acknowledgements.empty() && now - lastAck >= 1000)
        acknowledge(now);
    std::vector<std::pair<Channel, uint32_t>> expired;
    for (const auto &item : pending)
        if (now - item.created > lifetime(item.channel,item.flags))
            expired.emplace_back(item.channel, item.id);
    for (auto [channel, id] : expired)
    {
        if (channel == Channel::input || channel == Channel::cursor)
        {
            failure=channel==Channel::input?"UDP input acknowledgement timed out":"UDP cursor acknowledgement timed out";
            for(const auto& item:pending)if(item.channel==channel&&item.id==id)
                std::fprintf(stderr,"UDP_TIMEOUT channel=%u message=%u age_us=%llu sent_fragments=%zu remaining=%zu outstanding=%zu\n",unsigned(channel),id,static_cast<unsigned long long>(now-item.created),item.next,item.remaining,outstanding.size());
            broken = true;
            return;
        }
        expire(channel, id);
    }
    bool missingVideo = false;
    uint32_t missingId = expected[0];
    for (auto it = incoming.begin(); it != incoming.end();)
    {
        if (now - it->second.created > lifetime(it->second.channel,it->second.flags))
        {
            if (it->second.channel == Channel::input)
            {
                failure="UDP input sequence gap timed out";
                broken = true;
                return;
            }
            if (it->second.channel == Channel::video)
                missingVideo = true;
            incomingBytes -= it->second.bytes.size();
            it = incoming.erase(it);
        }
        else
            ++it;
    }
    // A wholly lost video message has no reassembly object of its own.
    for (const auto &[key, item] : incoming)
        if (item.channel == Channel::video && newer(item.id, expected[0]) && now - item.created > 70'000)
            missingVideo = true;
    if (missingVideo)
        videoGap(missingId);
    if(waitingForKey&&now-lastRecovery>=150'000&&std::none_of(incoming.begin(),incoming.end(),[](const auto& entry){return entry.second.channel==Channel::video&&(entry.second.flags&keyframe);})){
        lastRecovery=now;delivery({Channel::local,0,{1}});
    }
    unsigned repairs = 0;
    auto retryAfter = std::clamp(stats.rttUs ? stats.rttUs + rttVariation*4 : 50'000u, 25'000u, 100'000u);
    for (auto &[number, item] : outstanding)
    {
        if (repairs >= 32)
            break;
        auto delay=std::min(150'000u,retryAfter*(1u<<std::min(item.retries,3u)));
        if (now - item.last >= delay &&
            (item.channel==Channel::input || takeCredit(item.bytes.size(),now)))
        {
            output(item.bytes);
            stats.sentBytes += item.bytes.size();
            ++stats.sentPackets;
            ++stats.retransmitted;
            stats.retransmittedBytes+=item.bytes.size();
            ++item.retries;
            item.last = now;
            ++repairs;
        }
    }
    flush(now);
    if (now - lastAdapt >= 500'000)
    {
        auto sent = stats.sentPackets - sentCheckpoint, retries = stats.retransmitted - retryCheckpoint;
        auto interval=now-lastAdapt;
        uint64_t expectedBytes=uint64_t(stats.targetMbps)*1'000'000*interval/8/1'000'000;
        bool loaded=(stats.sentBytes-byteCheckpoint)*100>=expectedBytes*40;
        bool pressure=false;
        for(const auto& item:pending)if(item.channel==Channel::video){
            auto wireBytes=item.bytes.size()+((item.bytes.size()+fragmentSize-1)/fragmentSize)*headerSize;
            auto serialization=wireBytes*8/((stats.targetMbps+4)*5/4);
            auto expectedAge=serialization+stats.minimumRttUs*2+20'000;
            if(now-item.created>expectedAge)pressure=true;
        }
        // Audio and delayed/batched ACKs can cause retries without a video
        // bottleneck. Reduce quality only when video is persistently queued.
        pressureIntervals=pressure ? pressureIntervals+1:0;
        bool congested = sent >= 50 && loaded && pressureIntervals>=2 &&
                         ((retries * 100 > sent * 2) ||
                          (stats.minimumRttUs && stats.rttUs > stats.minimumRttUs + 8000));
        if (congested)
        {
            stats.targetMbps = std::max(2u, stats.targetMbps * 85 / 100);
            stableSince = now;
        }
        else if (now - stableSince >= 2'000'000)
        {
            stats.targetMbps = std::min(ceiling, stats.targetMbps + 1);
            stableSince = now;
        }
        sentCheckpoint = stats.sentPackets;
        retryCheckpoint = stats.retransmitted;
        byteCheckpoint=stats.sentBytes;
        lastAdapt = now;
    }
}
} // namespace arcsec::udp
