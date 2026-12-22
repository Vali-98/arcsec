#pragma once
#include <cstdint>
#include <string>
#include <vector>
struct HostStatus {
    bool error;
    unsigned width, height, bitrate;
    std::string message;
    unsigned kind=1;
};
bool readHostStatus(const std::vector<unsigned char>& packet, HostStatus& status);
