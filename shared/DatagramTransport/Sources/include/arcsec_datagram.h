#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif
    typedef struct ArcsecUdp ArcsecUdp;
    typedef struct ArcsecUdpStats
    {
        uint64_t sent_bytes, received_bytes, sent_packets, received_packets, retransmitted, expired, invalid;
        uint32_t rtt_us, minimum_rtt_us, target_mbps;
        uint64_t pending_bytes;
        uint64_t sent_payload[4],received_payload[4];
        uint64_t sent_data_headers,received_data_headers,sent_control_bytes,received_control_bytes;
        uint64_t retransmitted_bytes,duplicate_payload_bytes;
    } ArcsecUdpStats;
    ArcsecUdp *arcsec_udp_create(const char *peer, uint16_t port, const uint8_t session[16], int server,
                                 uint32_t maximum_mbps);
    void arcsec_udp_destroy(ArcsecUdp *);
    void arcsec_udp_stop(ArcsecUdp *);
    int arcsec_udp_ready(ArcsecUdp *);
    int arcsec_udp_can_video(ArcsecUdp *);
    int arcsec_udp_send(ArcsecUdp *, uint8_t channel, uint8_t flags, const uint8_t *bytes, size_t length);
    int arcsec_udp_receive(ArcsecUdp *, uint8_t *channel, uint8_t *flags, uint8_t *bytes, size_t capacity,
                           size_t *length, uint32_t timeout_ms);
    void arcsec_udp_bitrate(ArcsecUdp *, uint32_t);
    ArcsecUdpStats arcsec_udp_stats(ArcsecUdp *);
#ifdef __cplusplus
}
#endif
