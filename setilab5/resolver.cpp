#include "resolver.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <random>
#include <system_error>

#include "dns.hpp"

namespace {
constexpr auto kAttemptTimeout = std::chrono::seconds(2);
constexpr int kMaxAttempts = 3;
constexpr size_t kMaxPending = 60000;
constexpr size_t kMaxAddrs = 8;
constexpr size_t kRecvBufSize = 4096;
constexpr int kMaxRecvPerEvent = 64;
constexpr int kRcodeNxDomain = 3;
constexpr int kTimerSlackMs = 1;
}

DnsResolver::DnsResolver(Epoll& epoll, Logger& logger, const sockaddr_in& server)
    : logger_(logger),
      fd_(socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)),
      watch_(epoll, *this),
      server_(server),
      nextId_(static_cast<Id>(std::random_device{}())) {
    if (!fd_.valid()) throw std::system_error(errno, std::generic_category(), "socket(udp)");
    if (!watch_.set(fd_.get(), EPOLLIN)) {
        throw std::system_error(errno, std::generic_category(), "epoll_ctl(udp)");
    }

    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &server_.sin_addr, ip, sizeof ip);
    logger_.print("DNS resolver %s:%u", ip, ntohs(server_.sin_port));
}

bool DnsResolver::resolve(const std::string& host, Callback callback, Id& id) {
    if (pending_.size() >= kMaxPending) return false;
    std::string name = dns::normalizeHost(host);
    do {
        id = nextId_++;
    } while (pending_.count(id));

    std::vector<uint8_t> query;
    if (!dns::buildQuery(id, name, query)) return false;
    logger_.print("resolve %s", name.c_str());
    auto deadline = Clock::now() + kAttemptTimeout;
    auto result = pending_.emplace(id, Request{name, deadline, std::move(callback), std::move(query), 0});
    deadlines_.emplace_back(deadline, id);
    Request& req = result.first->second;
    if (transmit(req)) {
        req.attempts = 1;
    } else {
        req.deadline = Clock::now() + kAttemptTimeout;
        deadlines_.emplace_back(req.deadline, id);
    }
    return true;
}

bool DnsResolver::transmit(Request& req) {
    ssize_t r;
    do {
        r = sendto(fd_.get(), req.query.data(), req.query.size(), 0, reinterpret_cast<const sockaddr*>(&server_),
                   sizeof server_);
    } while (r < 0 && errno == EINTR);
    if (r >= 0) return true;
    int err = errno;
    if (err == EAGAIN || err == EWOULDBLOCK) return false;
    logger_.print("WARNING: resolve %s: cannot send query (attempt %d of %d): %s", req.host.c_str(), req.attempts,
                  kMaxAttempts, std::strerror(err));
    return false;
}

void DnsResolver::cancel(Id id) { pending_.erase(id); }

void DnsResolver::onEvent(uint32_t) {
    uint8_t buf[kRecvBufSize];
    for (int i = 0; i < kMaxRecvPerEvent; ++i) {
        sockaddr_in from{};
        socklen_t fl = sizeof from;
        ssize_t r = recvfrom(fd_.get(), buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fl);
        if (r < 0) {
            if (errno == EINTR) continue;
            return;
        }
        if (from.sin_addr.s_addr != server_.sin_addr.s_addr || from.sin_port != server_.sin_port) continue;

        dns::Answer a;
        if (!dns::parseResponse(buf, static_cast<size_t>(r), a)) continue;
        auto it = pending_.find(a.id);
        if (it == pending_.end() || it->second.host != a.qname) continue;

        Callback cb = std::move(it->second.callback);
        pending_.erase(it);
        if (a.rcode != 0) {
            logger_.print("ERROR: resolve %s: DNS error (rcode %d%s)", a.qname.c_str(), a.rcode,
                          a.rcode == kRcodeNxDomain ? ", NXDOMAIN" : "");
            a.addrs.clear();
        } else if (a.addrs.empty()) {
            logger_.print("ERROR: resolve %s: no A records", a.qname.c_str());
        }
        if (a.addrs.size() > kMaxAddrs) a.addrs.resize(kMaxAddrs);
        cb(std::move(a.addrs));
    }
}

int DnsResolver::processTimeouts() {
    auto now = Clock::now();
    while (!deadlines_.empty()) {
        auto [deadline, id] = deadlines_.front();
        auto it = pending_.find(id);
        if (it == pending_.end() || it->second.deadline != deadline) {
            deadlines_.pop_front();
            continue;
        }
        if (deadline > now) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            return static_cast<int>(ms) + kTimerSlackMs;
        }
        deadlines_.pop_front();
        Request& req = it->second;
        if (req.attempts < kMaxAttempts) {
            if (transmit(req)) {
                ++req.attempts;
                logger_.print("resolve %s: no answer, attempt %d of %d", req.host.c_str(), req.attempts,
                              kMaxAttempts);
            }
            req.deadline = Clock::now() + kAttemptTimeout;
            deadlines_.emplace_back(req.deadline, id);
            continue;
        }
        logger_.print("ERROR: resolve %s: no answer after %d attempts", req.host.c_str(), req.attempts);
        Callback cb = std::move(req.callback);
        pending_.erase(it);
        cb({});
    }
    return -1;
}