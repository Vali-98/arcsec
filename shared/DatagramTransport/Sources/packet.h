#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace arcsec::udp
{
constexpr size_t headerSize = 44, datagramSize = 1200, fragmentSize = datagramSize - headerSize;
constexpr size_t maximumMessage = 4 * 1024 * 1024,
                 maximumFragments = (maximumMessage + fragmentSize - 1) / fragmentSize;
using SessionId = std::array<uint8_t, 16>;
enum class Kind : uint8_t
{
    hello = 1,
    welcome = 2,
    data = 3,
    ack = 4,
    ping = 5,
    pong = 6,
    abandon = 7
};
enum class Channel : uint8_t
{
    video = 1,
    audio = 2,
    input = 3,
    cursor = 4,
    local = 255
};
constexpr uint8_t keyframe = 1;
struct Packet
{
    Kind kind = Kind::data;
    Channel channel = Channel::video;
    uint8_t flags = 0;
    SessionId session{};
    uint32_t sequence = 0, message = 0, total = 0, time = 0;
    uint16_t fragment = 0, fragments = 0;
    std::span<const uint8_t> payload;
};
bool newer(uint32_t a, uint32_t b);
bool decode(std::span<const uint8_t>, Packet &);
std::vector<uint8_t> encode(const Packet &);
uint32_t read32(std::span<const uint8_t>, size_t);
void write32(std::vector<uint8_t> &, uint32_t);
} // namespace arcsec::udp
