#include "datagram_link.h"
#include <algorithm>
#include <chrono>
#include <stdexcept>

using namespace arcsec::udp;
DatagramLink::DatagramLink(std::string peer, const std::string &offer, unsigned bitrate)
{
    auto marker = offer.find("udp-v1:");
    if (marker == std::string::npos)
        throw std::runtime_error("Update ArcsecHost to use UDP streaming");
    auto start = marker + 7;
    if (offer.size() < start + 33 || offer[start + 32] != ':')
        throw std::runtime_error("Invalid UDP session offer");
    SessionId id{};
    auto digit = [](char value) -> unsigned {
        if (value >= '0' && value <= '9')
            return value - '0';
        if (value >= 'a' && value <= 'f')
            return value - 'a' + 10;
        if (value >= 'A' && value <= 'F')
            return value - 'A' + 10;
        throw std::runtime_error("Invalid UDP session offer");
    };
    for (size_t i = 0; i < id.size(); ++i)
        id[i] = static_cast<uint8_t>(digit(offer[start + i * 2]) * 16 + digit(offer[start + i * 2 + 1]));
    auto portStart = start + 33, portEnd = offer.find(';', portStart);
    auto text = offer.substr(portStart, portEnd - portStart);
    size_t used = 0;
    auto port = std::stoul(text, &used);
    if (used != text.size() || port < 1 || port > 65535)
        throw std::runtime_error("Invalid UDP session port");
    endpoint = std::make_unique<Endpoint>(std::move(peer), static_cast<uint16_t>(port), id, false, bitrate);
    if (!endpoint->waitReady(2200))
        throw std::runtime_error("Cannot establish UDP streaming. Allow UDP 47991 for ArcsecHost.");
}
bool DatagramLink::sendInput(std::span<const unsigned char> bytes)
{
    return endpoint->send(Channel::input, 0, bytes);
}
void DatagramLink::injectControl(std::vector<unsigned char> bytes)
{
    endpoint->inject(std::move(bytes));
}
void DatagramLink::shutdown(std::string reason)
{
    endpoint->shutdown(std::move(reason));
}
bool DatagramLink::receive(std::vector<unsigned char> &bytes, uint32_t *assemblyUs)
{
    while (framed.empty())
    {
        Message message;
        auto result = endpoint->receive(message, 100);
        if (result < 0){
            if(auto reason=endpoint->error();!reason.empty())throw std::runtime_error(reason);
            return false;
        }
        if (!result)
            continue;
        if (message.channel == Channel::local)
        {
            if (message.flags == 2)
            {
                bytes = std::move(message.bytes);
                if (assemblyUs)
                    *assemblyUs = 0;
                return true;
            }
            if (message.bytes == std::vector<uint8_t>{1})
            {
                auto time = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                                      std::chrono::steady_clock::now().time_since_epoch())
                                                      .count());
                if (time - lastKeyframeRequest >= 100'000)
                {
                    std::vector<uint8_t> request;
                    for (uint32_t word : {0x41524349u, 13u, 0u, 0u, 0u, 0u})
                        write32(request, word);
                    if (!sendInput(request))
                        return false;
                    lastKeyframeRequest = time;
                }
            }
            continue;
        }
        if (message.channel != Channel::video && message.channel != Channel::audio &&
            message.channel != Channel::cursor)
            throw std::runtime_error("Unexpected UDP message channel");
        auto view = std::span(message.bytes);
        size_t offset = 0;
        while (offset < view.size())
        {
            if (view.size() - offset < 4)
                throw std::runtime_error("Invalid UDP media framing");
            auto length = read32(view, offset);
            offset += 4;
            if (!length || length > maximumMessage || length > view.size() - offset || framed.size() >= 2)
                throw std::runtime_error("Invalid UDP media length");
            framed.emplace_back(view.begin() + offset, view.begin() + offset + length);
            offset += length;
        }
        lastAssemblyUs = message.assemblyUs;
    }
    bytes = std::move(framed.front());
    framed.pop_front();
    if (assemblyUs)
        *assemblyUs = lastAssemblyUs;
    return true;
}
