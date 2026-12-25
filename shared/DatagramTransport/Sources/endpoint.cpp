#include "endpoint.h"
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <cstdio>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#endif

namespace arcsec::udp
{
namespace
{
uint64_t now()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}
#ifdef _WIN32
using Socket = SOCKET;
constexpr auto invalidSocket = INVALID_SOCKET;
void closeSocket(Socket value)
{
    closesocket(value);
}
bool wouldBlock()
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}
#else
using Socket = int;
constexpr auto invalidSocket = -1;
void closeSocket(Socket value)
{
    close(value);
}
bool wouldBlock()
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}
#endif
} // namespace
struct Endpoint::Impl
{
    Socket socket = invalidSocket;
    sockaddr_in remote{};
    uint16_t localPort = 0;
    bool server = false, remoteKnown = false, stopped = false, broken = false, networkStarted = false;
    SessionId session;
    std::string reason;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Message> messages, controls;
    size_t messageBytes = 0;
    Core core;
    std::thread thread;
    Impl(std::string peer, uint16_t port, SessionId id, bool listen, unsigned rate)
        : server(listen), session(id), core(
                                           id, listen, rate, [this](auto bytes) {  write(bytes); },
                                           [this](auto message) {  deliver(std::move(message)); })
    {
        try
        {
#ifdef _WIN32
            WSADATA data{};
            if (WSAStartup(MAKEWORD(2, 2), &data))
                throw std::runtime_error("Cannot start UDP networking");
            networkStarted = true;
#endif
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            addrinfo *addresses = nullptr;
            if (getaddrinfo(peer.c_str(), nullptr, &hints, &addresses) || !addresses)
                throw std::runtime_error("Cannot resolve UDP peer");
            remote = *reinterpret_cast<sockaddr_in *>(addresses->ai_addr);
            freeaddrinfo(addresses);
            remote.sin_port = htons(port);
            socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (socket == invalidSocket)
                throw std::runtime_error("Cannot create UDP socket");
            int size = 2 * 1024 * 1024;
            setsockopt(socket, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&size), sizeof(size));
            setsockopt(socket, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char *>(&size), sizeof(size));
#ifdef _WIN32
            BOOL exclusive = TRUE;
            setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&exclusive),
                       sizeof(exclusive));
            u_long nonblocking = 1;
            if (ioctlsocket(socket, FIONBIO, &nonblocking))
                throw std::runtime_error("Cannot configure UDP socket");
#else
            if (fcntl(socket, F_SETFL, fcntl(socket, F_GETFL) | O_NONBLOCK) < 0)
                throw std::runtime_error("Cannot configure UDP socket");
#endif
            sockaddr_in local{};
            local.sin_family = AF_INET;
            local.sin_addr.s_addr = htonl(INADDR_ANY);
            local.sin_port = htons(listen ? port : 0);
            if (bind(socket, reinterpret_cast<const sockaddr *>(&local), sizeof(local)))
                throw std::runtime_error("UDP port is unavailable");
#ifdef _WIN32
            int length = sizeof(local);
#else
            socklen_t length = sizeof(local);
#endif
            if (getsockname(socket, reinterpret_cast<sockaddr *>(&local), &length))
                throw std::runtime_error("Cannot inspect UDP socket");
            localPort = ntohs(local.sin_port);
            remoteKnown = !listen;
            thread = std::thread([this] {  run(); });
        }
        catch (...)
        {
            cleanup();
            throw;
        }
    }
    ~Impl()
    {
        stop();
        if (thread.joinable())
            thread.join();
        cleanup();
    }
    void cleanup()
    {
        if (socket != invalidSocket)
        {
            closeSocket(socket);
            socket = invalidSocket;
        }
#ifdef _WIN32
        if (networkStarted)
        {
            WSACleanup();
            networkStarted = false;
        }
#endif
    }
    void stop(std::string message={})
    {
        std::lock_guard lock(mutex);
        if(!stopped&&!message.empty()&&reason.empty())reason=std::move(message);
        stopped = true;
        changed.notify_all();
    }
    void fail(std::string message)
    {
        std::fprintf(stderr,"UDP_FAILURE %s\n",message.c_str());
        broken = true;
        reason = std::move(message);
        changed.notify_all();
    }
    void write(const std::vector<uint8_t> &bytes)
    {
        if (!remoteKnown || stopped || broken)
            return;
        auto count =
            sendto(socket, reinterpret_cast<const char *>(bytes.data()), static_cast<int>(bytes.size()), 0,
                   reinterpret_cast<const sockaddr *>(&remote), sizeof(remote));
        if (count < 0 && !wouldBlock())
            fail("UDP send failed");
    }
    void deliver(Message message)
    {
        if (messages.size() >= 256 || messageBytes + message.bytes.size() > 16 * 1024 * 1024)
        {
            fail("UDP receive queue exceeded its limit");
            return;
        }
        messageBytes += message.bytes.size();
        messages.push_back(std::move(message));
        changed.notify_all();
    }
    void run()
    {
        std::array<uint8_t, 2048> bytes{};
        for (;;)
        {
            {
                std::lock_guard lock(mutex);
                if (stopped || broken)
                    break;
            }
            fd_set read;
            FD_ZERO(&read);
            FD_SET(socket, &read);
            timeval timeout{0, 2000};
            int count = select(static_cast<int>(socket + 1), &read, nullptr, nullptr, &timeout);
            if (count < 0)
            {
                std::lock_guard lock(mutex);
                if (!stopped)
                    fail("UDP receive failed");
                break;
            }
            // A finite receive batch allows timers and application sends to run.
            for (unsigned batch = 0; count && batch < 128; ++batch)
            {
                sockaddr_in source{};
#ifdef _WIN32
                int length = sizeof(source);
#else
                socklen_t length = sizeof(source);
#endif
                auto received =
                    recvfrom(socket, reinterpret_cast<char *>(bytes.data()), static_cast<int>(bytes.size()),
                             0, reinterpret_cast<sockaddr *>(&source), &length);
                if (received < 0)
                {
#ifdef _WIN32
                    if (WSAGetLastError() == WSAEMSGSIZE)
                        continue;
#endif
                    if (wouldBlock())
                        break;
                    std::lock_guard lock(mutex);
                    if (!stopped)
                        fail("UDP receive failed");
                    break;
                }
                std::lock_guard lock(mutex);
                if (stopped || broken)
                    break;
                if (source.sin_addr.s_addr != remote.sin_addr.s_addr)
                    continue;
                if (!remoteKnown)
                {
                    Packet hello;
                    auto view = std::span(bytes.data(), static_cast<size_t>(received));
                    if (!decode(view, hello) || hello.kind != Kind::hello || hello.session != session)
                        continue;
                    remote = source;
                    remoteKnown = true;
                }
                if (source.sin_port != remote.sin_port)
                    continue;
                core.receive(std::span(bytes.data(), static_cast<size_t>(received)), now());
                changed.notify_all();
            }
            // Drain queued ACKs before deciding that an outstanding packet
            // needs retransmission. A tick per received packet races the rest
            // of an already-arrived ACK batch.
            {
                std::lock_guard lock(mutex);
                core.tick(now());
                if(core.failed())fail(core.error());
                changed.notify_all();
            }
        }
        std::lock_guard lock(mutex);
        changed.notify_all();
    }
};
Endpoint::Endpoint(std::string peer, uint16_t port, SessionId session, bool server, unsigned rate)
    : impl(std::make_unique<Impl>(std::move(peer), port, session, server, rate))
{
}
Endpoint::~Endpoint() = default;
bool Endpoint::waitReady(unsigned milliseconds)
{
    std::unique_lock lock(impl->mutex);
    impl->changed.wait_for(lock, std::chrono::milliseconds(milliseconds),
                           [&] { return impl->stopped || impl->broken || impl->core.ready(); });
    return !impl->stopped && !impl->broken && impl->core.ready();
}
bool Endpoint::ready()
{
    std::lock_guard lock(impl->mutex);
    return !impl->stopped && !impl->broken && impl->core.ready();
}
bool Endpoint::failed()
{
    std::lock_guard lock(impl->mutex);
    return impl->broken || impl->stopped;
}
bool Endpoint::canSendVideo()
{
    std::lock_guard lock(impl->mutex);
    return !impl->stopped && !impl->broken && impl->core.canSendVideo();
}
bool Endpoint::send(Channel channel, uint8_t flags, std::span<const uint8_t> bytes)
{
    std::lock_guard lock(impl->mutex);
    if (impl->stopped || impl->broken)
        return false;
    auto accepted = impl->core.send(channel, flags, bytes, now());
    if (accepted)
        impl->core.tick(now());
    return accepted && !impl->broken;
}
int Endpoint::receive(Message &message, unsigned milliseconds)
{
    std::unique_lock lock(impl->mutex);
    impl->changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [&] {
        return impl->stopped || impl->broken || !impl->messages.empty() || !impl->controls.empty();
    });
    auto &queue = impl->controls.empty() ? impl->messages : impl->controls;
    if (queue.empty())
        return impl->stopped || impl->broken ? -1 : 0;
    message = std::move(queue.front());
    queue.pop_front();
    impl->messageBytes -= message.bytes.size();
    return 1;
}
void Endpoint::inject(std::vector<uint8_t> bytes)
{
    std::lock_guard lock(impl->mutex);
    if (!impl->stopped && !impl->broken)
    {
        if (impl->messages.size() + impl->controls.size() >= 256 ||
            impl->messageBytes + bytes.size() > 16 * 1024 * 1024)
        {
            impl->fail("UDP receive queue exceeded its limit");
            return;
        }
        impl->messageBytes += bytes.size();
        impl->controls.push_back({Channel::local, 2, std::move(bytes)});
        impl->changed.notify_all();
    }
}
void Endpoint::shutdown(std::string reason)
{
    impl->stop(std::move(reason));
}
void Endpoint::setBitrate(unsigned value)
{
    std::lock_guard lock(impl->mutex);
    impl->core.setBitrate(value);
}
Statistics Endpoint::statistics()
{
    std::lock_guard lock(impl->mutex);
    return impl->core.statistics();
}
uint16_t Endpoint::port() const
{
    return impl->localPort;
}
std::string Endpoint::error()
{
    std::lock_guard lock(impl->mutex);
    return impl->reason;
}
} // namespace arcsec::udp
