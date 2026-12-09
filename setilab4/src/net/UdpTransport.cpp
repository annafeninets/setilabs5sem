#include "net/UdpTransport.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>

#include "core/Types.hpp"
#include "net/NetworkInterfaces.hpp"

namespace snakes {

namespace {
void setNonBlocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}
sockaddr_in toSockaddr(const Endpoint& ep) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ep.ip);
    a.sin_port = htons(ep.port);
    return a;
}
}  // namespace

UdpTransport::UdpTransport() {
    gameFd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (gameFd_ < 0) throw std::runtime_error(std::string("не удалось создать игровой сокет: ") + std::strerror(errno));
    int one = 1;
    setsockopt(gameFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in any{};
    any.sin_family = AF_INET;
    any.sin_addr.s_addr = htonl(INADDR_ANY);
    any.sin_port = 0;
    if (::bind(gameFd_, reinterpret_cast<sockaddr*>(&any), sizeof any) < 0)
        throw std::runtime_error(std::string("bind игрового сокета: ") + std::strerror(errno));
    socklen_t len = sizeof any;
    getsockname(gameFd_, reinterpret_cast<sockaddr*>(&any), &len);
    localPort_ = ntohs(any.sin_port);
    setNonBlocking(gameFd_);
    unsigned char loop = 1;
    unsigned char ttl = 2;
    setsockopt(gameFd_, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop);
    setsockopt(gameFd_, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);

    mcastFd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (mcastFd_ >= 0) {
        setsockopt(mcastFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#ifdef SO_REUSEPORT
        setsockopt(mcastFd_, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
#endif
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons(kMulticastPort);
        if (::bind(mcastFd_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) {
            ::close(mcastFd_);
            mcastFd_ = -1;
        } else {
            setNonBlocking(mcastFd_);
        }
    }
    refreshInterfaces();
}

UdpTransport::~UdpTransport() {
    if (gameFd_ >= 0) ::close(gameFd_);
    if (mcastFd_ >= 0) ::close(mcastFd_);
}

void UdpTransport::refreshInterfaces() {
    std::set<std::uint32_t> locals, sendable;
    auto ifaces = listLocalInterfaces();
    for (const auto& i : ifaces) {
        locals.insert(i.ip);
        if (i.multicast && !i.loopback) sendable.insert(i.ip);
    }
    localAddresses_ = std::move(locals);
    sendInterfaces_ = sendable;

    if (mcastFd_ < 0) return;

    ip_mreq mreq{};
    inet_pton(AF_INET, kMulticastGroup, &mreq.imr_multiaddr);

    for (auto it = joinedInterfaces_.begin(); it != joinedInterfaces_.end();) {
        if (*it == 0 || sendInterfaces_.count(*it)) {
            ++it;
            continue;
        }
        mreq.imr_interface.s_addr = htonl(*it);
        setsockopt(mcastFd_, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof mreq);
        it = joinedInterfaces_.erase(it);
    }

    if (!joinedInterfaces_.count(0)) {
        mreq.imr_interface.s_addr = htonl(INADDR_ANY);
        if (setsockopt(mcastFd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof mreq) == 0)
            joinedInterfaces_.insert(0);
    }
    for (std::uint32_t ip : sendInterfaces_) {
        if (joinedInterfaces_.count(ip)) continue;
        mreq.imr_interface.s_addr = htonl(ip);
        if (setsockopt(mcastFd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof mreq) == 0)
            joinedInterfaces_.insert(ip);
    }
}

void UdpTransport::sendTo(const Endpoint& to, const std::string& datagram) {
    sockaddr_in a = toSockaddr(to);
    ::sendto(gameFd_, datagram.data(), datagram.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
}

void UdpTransport::sendMulticast(const std::string& datagram) {
    sockaddr_in group{};
    group.sin_family = AF_INET;
    inet_pton(AF_INET, kMulticastGroup, &group.sin_addr);
    group.sin_port = htons(kMulticastPort);

    if (sendInterfaces_.empty()) {
        ::sendto(gameFd_, datagram.data(), datagram.size(), 0, reinterpret_cast<sockaddr*>(&group), sizeof group);
        return;
    }
    for (std::uint32_t ip : sendInterfaces_) {
        in_addr ifa{};
        ifa.s_addr = htonl(ip);
        if (setsockopt(gameFd_, IPPROTO_IP, IP_MULTICAST_IF, &ifa, sizeof ifa) != 0) continue;
        ::sendto(gameFd_, datagram.data(), datagram.size(), 0, reinterpret_cast<sockaddr*>(&group), sizeof group);
    }
}

bool UdpTransport::isSelf(const Endpoint& ep) const {
    if (ep.port != localPort_) return false;
    return localAddresses_.count(ep.ip) > 0 || (ep.ip >> 24) == 127 || ep.ip == 0;
}

Endpoint UdpTransport::localEndpoint() const {
    std::uint32_t chosen = 0;
    for (std::uint32_t ip : localAddresses_) {
        if ((ip >> 24) == 127) continue;
        chosen = ip;
        break;
    }
    if (chosen == 0 && !localAddresses_.empty()) chosen = *localAddresses_.begin();
    if (chosen == 0) chosen = 0x7F000001u;
    return Endpoint{chosen, localPort_};
}

void UdpTransport::receiveAll(bool multicastSocket, std::vector<Received>& out) {
    int fd = multicastSocket ? mcastFd_ : gameFd_;
    if (fd < 0) return;
    char buf[2048];
    for (int i = 0; i < 256; ++i) {
        sockaddr_in from{};
        socklen_t len = sizeof from;
        ssize_t n = ::recvfrom(fd, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
        if (n < 0) break;
        if (n == 0 || std::size_t(n) > kMaxDatagramBytes) continue;
        Endpoint ep{ntohl(from.sin_addr.s_addr), ntohs(from.sin_port)};
        out.push_back({ep, std::string(buf, std::size_t(n)), multicastSocket});
    }
}

}