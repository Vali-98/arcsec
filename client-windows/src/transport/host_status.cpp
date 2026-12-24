#include "host_status.h"
#include <stdexcept>
bool readHostStatus(const std::vector<unsigned char>& packet, HostStatus& status) {
    if (packet.size() < 4 || packet[0] != 'A' || packet[1] != 'R' || packet[2] != 'C' || packet[3] != 'S') return false;
    if (packet.size() < 24 || packet.size() > 32768) throw std::runtime_error("Invalid host status");
    auto word = [&](unsigned offset) { uint32_t value = 0; for (unsigned i=0; i<4; ++i) value = value*256 + packet[offset+i]; return value; };
    if (word(4) < 1 || word(4) > 5 || (word(4)!=5 && packet.size()>8192)) throw std::runtime_error("Unknown host status");
    status = {word(4) == 2, word(8), word(12), word(16), std::string(packet.begin()+24, packet.end())};
    status.kind=word(4);
    return true;
}
