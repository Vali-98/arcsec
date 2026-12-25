#include "include/arcsec_datagram.h"
#include "endpoint.h"
#include <algorithm>
#include <cstring>
struct ArcsecUdp
{
    arcsec::udp::Endpoint endpoint;
    ArcsecUdp(const char *peer, uint16_t port, arcsec::udp::SessionId id, bool server, unsigned rate)
        : endpoint(peer, port, id, server, rate)
    {
    }
};
extern "C"
{
    ArcsecUdp *arcsec_udp_create(const char *peer, uint16_t port, const uint8_t id[16], int server,
                                 uint32_t rate)
    {
        try
        {
            if (!peer || !id)
                return nullptr;
            arcsec::udp::SessionId session;
            std::copy_n(id, 16, session.begin());
            return new ArcsecUdp(peer, port, session, server != 0, rate);
        }
        catch (...)
        {
            return nullptr;
        }
    }
    void arcsec_udp_destroy(ArcsecUdp *value)
    {
        delete value;
    }
    void arcsec_udp_stop(ArcsecUdp *value)
    {
        if (value)
            value->endpoint.shutdown();
    }
    int arcsec_udp_ready(ArcsecUdp *value)
    {
        return value && value->endpoint.ready();
    }
    int arcsec_udp_can_video(ArcsecUdp *value)
    {
        return value && value->endpoint.canSendVideo();
    }
    int arcsec_udp_send(ArcsecUdp *value, uint8_t channel, uint8_t flags, const uint8_t *bytes, size_t length)
    {
        try
        {
            return value && bytes && channel >= 1 && channel <= 4 &&
                   value->endpoint.send(static_cast<arcsec::udp::Channel>(channel), flags, {bytes, length});
        }
        catch (...)
        {
            return 0;
        }
    }
    int arcsec_udp_receive(ArcsecUdp *value, uint8_t *channel, uint8_t *flags, uint8_t *bytes,
                           size_t capacity, size_t *length, uint32_t timeout)
    {
        try
        {
            if (!value || !channel || !flags || !bytes || !length)
                return -1;
            arcsec::udp::Message message;
            int result = value->endpoint.receive(message, timeout);
            if (result != 1)
                return result;
            if (message.bytes.size() > capacity)
                return -1;
            *channel = static_cast<uint8_t>(message.channel);
            *flags = message.flags;
            *length = message.bytes.size();
            std::memcpy(bytes, message.bytes.data(), message.bytes.size());
            return 1;
        }
        catch (...)
        {
            return -1;
        }
    }
    void arcsec_udp_bitrate(ArcsecUdp *value, uint32_t rate)
    {
        if (value)
            value->endpoint.setBitrate(rate);
    }
    ArcsecUdpStats arcsec_udp_stats(ArcsecUdp *value)
    {
        if (!value)
            return {};
        auto stats = value->endpoint.statistics();
        ArcsecUdpStats result{stats.sentBytes,
                stats.receivedBytes,
                stats.sentPackets,
                stats.receivedPackets,
                stats.retransmitted,
                stats.expired,
                stats.invalid,
                stats.rttUs,
                stats.minimumRttUs,
                stats.targetMbps,
                static_cast<uint64_t>(stats.pendingBytes)};
        std::copy(stats.sentPayload.begin(),stats.sentPayload.end(),result.sent_payload);
        std::copy(stats.receivedPayload.begin(),stats.receivedPayload.end(),result.received_payload);
        result.sent_data_headers=stats.sentDataHeaders;result.received_data_headers=stats.receivedDataHeaders;
        result.sent_control_bytes=stats.sentControlBytes;result.received_control_bytes=stats.receivedControlBytes;
        result.retransmitted_bytes=stats.retransmittedBytes;result.duplicate_payload_bytes=stats.duplicatePayloadBytes;
        return result;
    }
}
