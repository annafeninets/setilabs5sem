#include "server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace {
constexpr auto kAcceptRetryDelay = std::chrono::seconds(1);
constexpr int kTimerSlackMs = 1;
constexpr int kMaxAcceptsPerEvent = 64;

[[noreturn]] void fail(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}
}

Server::Server(uint16_t port, const sockaddr_in& dnsServer, CredentialStore credentials)
    : logger_(epoll_),
      listenFd_(socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)),
      listenWatch_(epoll_, *this),
      dns_(epoll_, logger_, dnsServer),
      credentials_(std::move(credentials)) {
    if (!listenFd_.valid()) fail("socket");
    int one = 1;
    setsockopt(listenFd_.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(port);
    if (bind(listenFd_.get(), reinterpret_cast<sockaddr*>(&sa), sizeof sa) < 0) fail("bind");
    if (listen(listenFd_.get(), SOMAXCONN) < 0) fail("listen");
    if (!listenWatch_.set(listenFd_.get(), EPOLLIN)) fail("epoll_ctl(listen)");
    logger_.print("SOCKS5 proxy listening on port %u", port);
    if (credentials_.empty()) {
        logger_.print("authentication: none (method 0x00)");
    } else {
        logger_.print("authentication: username/password, %zu users (method 0x02)", credentials_.size());
    }
}

void Server::run() {
    for (;;) {
        if (acceptPaused_ && Clock::now() >= acceptResumeAt_) resumeAccept();
        int timeout = dns_.processTimeouts();
        if (acceptPaused_) {
            int wait = msUntilAcceptResume();
            if (timeout < 0 || wait < timeout) timeout = wait;
        }
        if (nextSessionDeadline_ != Clock::time_point::max()) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          nextSessionDeadline_ - Clock::now())
                          .count();
            int wait = static_cast<int>(ms < 0 ? 0 : ms) + kTimerSlackMs;
            if (timeout < 0 || wait < timeout) timeout = wait;
        }
        epoll_.poll(timeout);
        if (Clock::now() >= nextSessionDeadline_) processSessionTimeouts();
        graveyard_.clear();
    }
}

void Server::armSessionDeadline(Session* session) {
    if (!session || session->closed()) return;
    int w = session->timeoutMs();
    if (w < 0) return;
    auto tp = Clock::now() + std::chrono::milliseconds(w);
    if (tp < nextSessionDeadline_) nextSessionDeadline_ = tp;
}

void Server::processSessionTimeouts() {
    nextSessionDeadline_ = Clock::time_point::max();
    if (sessions_.empty()) return;
    std::vector<Session*> timedOut;
    for (auto& entry : sessions_) {
        int w = entry.first->timeoutMs();
        if (w == 0) timedOut.push_back(entry.first);
        else if (w > 0) {
            auto tp = Clock::now() + std::chrono::milliseconds(w);
            if (tp < nextSessionDeadline_) nextSessionDeadline_ = tp;
        }
    }
    for (Session* s : timedOut) {
        if (!s->closed()) s->onTimeout();
    }
    if (!timedOut.empty()) {
        nextSessionDeadline_ = Clock::time_point::max();
        for (auto& entry : sessions_) {
            if (entry.first->closed()) continue;
            int w = entry.first->timeoutMs();
            if (w < 0) continue;
            auto tp = Clock::now() + std::chrono::milliseconds(w);
            if (tp < nextSessionDeadline_) nextSessionDeadline_ = tp;
        }
    }
}

void Server::onEvent(uint32_t) {
    for (int i = 0; i < kMaxAcceptsPerEvent; ++i) {
        int fd = accept4(listenFd_.get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            if (errno == EINTR || errno == ECONNABORTED) continue;
            logger_.print("ERROR: accept: %s", std::strerror(errno));
            pauseAccept();
            return;
        }
        auto session = std::make_unique<Session>(
            FileDescriptor(fd), epoll_, logger_, dns_, credentials_,
            [this](Session* s) { release(s); },
            [this](Session* s) { armSessionDeadline(s); });
        Session* raw = session.get();
        sessions_.emplace(raw, std::move(session));
        raw->start();
    }
}

void Server::release(Session* session) {
    auto it = sessions_.find(session);
    if (it == sessions_.end()) return;
    graveyard_.push_back(std::move(it->second));
    sessions_.erase(it);
    if (acceptPaused_) resumeAccept();
}

void Server::pauseAccept() {
    if (!listenWatch_.set(listenFd_.get(), 0)) fail("epoll_ctl(listen)");
    acceptPaused_ = true;
    acceptResumeAt_ = Clock::now() + kAcceptRetryDelay;
}

void Server::resumeAccept() {
    if (!listenWatch_.set(listenFd_.get(), EPOLLIN)) {
        logger_.print("ERROR: epoll_ctl(listen): %s", std::strerror(errno));
        acceptResumeAt_ = Clock::now() + kAcceptRetryDelay;
        return;
    }
    acceptPaused_ = false;
}

int Server::msUntilAcceptResume() const {
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(acceptResumeAt_ - Clock::now()).count();
    return static_cast<int>(left < 0 ? 0 : left) + kTimerSlackMs;
}