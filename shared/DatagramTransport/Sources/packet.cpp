#include "packet.h"
#include <algorithm>
#include <bit>
#include <stdexcept>

namespace arcsec::udp
{
bool newer(uint32_t a, uint32_t b)
{
    return std::bit_cast<int32_t>(a - b) > 0;
}
uint32_t read32(std::span<const uint8_t> bytes, size_t offset)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value = value * 256 + bytes[offset + i];
    return value;
}
void write32(std::vector<uint8_t> &out, uint32_t value)
{
    for (int n = 3; n >= 0; --n)
        out.push_back(static_cast<uint8_t>(value >> (n * 8)));
}
bool decode(std::span<const uint8_t> bytes, Packet &result)
{
    if (bytes.size() < headerSize || bytes.size() > datagramSize || read32(bytes, 0) != 0x41524355 ||
        bytes[4] != 1)
        return false;
    auto kind = bytes[5], channel = bytes[6], flags = bytes[7];
    if (kind < 1 || kind > 7 || channel < 1 || channel > 4 || (flags & ~keyframe) != 0)
        return false;
    Packet packet;
    packet.kind = static_cast<Kind>(kind);
    packet.channel = static_cast<Channel>(channel);
    packet.flags = flags;
    std::copy_n(bytes.begin() + 8, 16, packet.session.begin());
    packet.sequence = read32(bytes, 24);
    packet.message = read32(bytes, 28);
    packet.fragment = uint16_t(bytes[32] * 256 + bytes[33]);
    packet.fragments = uint16_t(bytes[34] * 256 + bytes[35]);
    packet.total = read32(bytes, 36);
    packet.time = read32(bytes, 40);
    packet.payload = bytes.subspan(headerSize);
    if (packet.kind == Kind::data)
    {
        if (!packet.total || packet.total > maximumMessage || !packet.fragments ||
            packet.fragments > maximumFragments || packet.fragment >= packet.fragments)
            return false;
        if (packet.fragments != (packet.total + fragmentSize - 1) / fragmentSize)
            return false;
        auto offset = size_t(packet.fragment) * fragmentSize;
        if (packet.payload.size() != std::min(fragmentSize, size_t(packet.total) - offset))
            return false;
        if (packet.channel == Channel::input && (packet.total != 24 || packet.fragments != 1 || packet.flags))
            return false;
        if (packet.channel != Channel::video && packet.flags)
            return false;
    }
    else if (packet.kind == Kind::ack)
    {
        if (packet.payload.empty() || packet.payload.size() % 4 || packet.payload.size() > 256 ||
            packet.total != packet.payload.size() || packet.fragments || packet.fragment || packet.sequence ||
            packet.message || flags)
            return false;
    }
    else if (packet.total || packet.fragments || packet.fragment || !packet.payload.empty() || flags)
        return false;
    result = packet;
    return true;
}
std::vector<uint8_t> encode(const Packet &packet)
{
    if (packet.payload.size() > fragmentSize)
        throw std::runtime_error("UDP packet exceeds size limit");
    std::vector<uint8_t> out;
    out.reserve(headerSize + packet.payload.size());
    write32(out, 0x41524355);
    out.insert(out.end(),
               {1, static_cast<uint8_t>(packet.kind), static_cast<uint8_t>(packet.channel), packet.flags});
    out.insert(out.end(), packet.session.begin(), packet.session.end());
    write32(out, packet.sequence);
    write32(out, packet.message);
    out.push_back(static_cast<uint8_t>(packet.fragment >> 8));
    out.push_back(static_cast<uint8_t>(packet.fragment));
    out.push_back(static_cast<uint8_t>(packet.fragments >> 8));
    out.push_back(static_cast<uint8_t>(packet.fragments));
    write32(out, packet.total);
    write32(out, packet.time);
    out.insert(out.end(), packet.payload.begin(), packet.payload.end());
    return out;
}
} // namespace arcsec::udp
