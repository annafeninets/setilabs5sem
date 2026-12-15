#include "session.hpp"

#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <chrono>
#include <cstring>

#include "socks5.hpp"

namespace {
constexpr size_t kBufSize = 64 * 1024;
constexpr size_t kLogBufSize = 512;
constexpr auto kFailTimeout = std::chrono::seconds(10);
constexpr auto kHandshakeTimeout = std::chrono::seconds(10);
constexpr auto kConnectTimeout = std::chrono::seconds(10);
constexpr auto kDnsTimeout = std::chrono::seconds(8);
using Clock = std::chrono::steady_clock;

std::string printable(const std::string& text) {
    std::string out(text);
    for (char& ch : out) {
        if (!std::isprint(static_cast<unsigned char>(ch))) ch = '?';
    }
    return out;
}

bool peerGone(int err) { return err == ECONNRESET || err == EPIPE; }

void setNoDelay(int fd) {
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}
}

Session::Session(FileDescriptor client, Epoll& epoll, Logger& logger, DnsResolver& dns,
                 const CredentialStore& credentials, ClosedCallback onClosed,
                 DeadlineCallback onDeadline)
    : client_(std::move(client)),
      epoll_(epoll),
      logger_(logger),
      dns_(dns),
      credentials_(credentials),
      onClosed_(std::move(onClosed)),
      onDeadline_(std::move(onDeadline)),
      clientSide_(*this, true),
      remoteSide_(*this, false),
      clientWatch_(epoll, clientSide_),
      remoteWatch_(epoll, remoteSide_),
      c2r_(kBufSize),
      r2c_(kBufSize) {}

void Session::log(const char* fmt, ...) const {
    char msg[kLogBufSize];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    logger_.print("[%s] %s", peer_.c_str(), msg);
}

void Session::start() {
    sockaddr_in pa{};
    socklen_t pl = sizeof pa;
    char ip[INET_ADDRSTRLEN] = "?";
    if (getpeername(client_.get(), reinterpret_cast<sockaddr*>(&pa), &pl) == 0)
        inet_ntop(AF_INET, &pa.sin_addr, ip, sizeof ip);
    peer_ = std::string(ip) + ":" + std::to_string(ntohs(pa.sin_port));
    setNoDelay(client_.get());
    stateDeadline_ = Clock::now() + kHandshakeTimeout;
    armDeadline();
    if (!clientWatch_.set(client_.get(), EPOLLIN | EPOLLET)) {
        log("ERROR: epoll_ctl: %s", std::strerror(errno));
        close();
    }
}

void Session::armDeadline() {
    if (onDeadline_) onDeadline_(this);
}

void Session::closeRemote() {
    remoteWatch_.remove();
    remote_.reset();
}

void Session::close() {
    if (closed_) return;
    closed_ = true;
    if (dnsPending_) dns_.cancel(dnsId_);
    dnsPending_ = false;
    clientWatch_.remove();
    client_.reset();
    closeRemote();
    onClosed_(this);
}

void Session::fail(uint8_t replyCode, const std::string& reason) {
    log("ERROR: %s (reply 0x%02X)", reason.c_str(), replyCode);
    closeRemote();
    if (dnsPending_) dns_.cancel(dnsId_);
    dnsPending_ = false;
    c2r_.clear();
    state_ = State::Failing;
    failDeadline_ = Clock::now() + kFailTimeout;
    armDeadline();
    if (clientWrShut_) return close();
    auto msg = socks5::makeReply(replyCode);
    r2c_.append(msg.data(), msg.size());
    progress();
}

void Session::clientWriteBroken() {
    r2c_.clear();
    clientWrShut_ = true;
    bool canForward = (state_ == State::Resolving || state_ == State::Connecting) && !c2r_.empty();
    if (state_ != State::Relay && !canForward) close();
}

void Session::remoteWriteBroken() {
    c2r_.clear();
    remoteWrShut_ = true;
}

void Session::onClientEvent(uint32_t ev) {
    if (closed_) return;
    if (ev & (EPOLLIN | EPOLLHUP | EPOLLERR)) {
        for (;;) {
            if (state_ == State::Failing || clientEof_ || remoteWrShut_ || c2r_.space() == 0) break;
            size_t before = c2r_.space();
            readClient();
            if (closed_) return;
            if (c2r_.space() == before) break;
        }
        if ((ev & (EPOLLHUP | EPOLLERR)) && !clientEof_) {
            if (c2r_.space() > 0) clientEof_ = true;
            else clientHup_ = true;
        }
    }
    progress();
}

void Session::onRemoteEvent(uint32_t ev) {
    if (closed_) return;
    if (state_ == State::Connecting) return onConnectResult();
    if (ev & (EPOLLIN | EPOLLHUP | EPOLLERR)) {
        for (;;) {
            if (state_ != State::Relay || remoteEof_ || clientWrShut_ || r2c_.space() == 0) break;
            size_t before = r2c_.space();
            readRemote();
            if (closed_) return;
            if (r2c_.space() == before) break;
        }
        if ((ev & (EPOLLHUP | EPOLLERR)) && !remoteEof_) {
            if (r2c_.space() > 0) remoteEof_ = true;
            else remoteHup_ = true;
        }
    }
    progress();
}

void Session::readClient() {
    if (state_ == State::Failing || clientEof_ || remoteWrShut_) return;
    if (c2r_.space() == 0) return;
    size_t n;
    uint8_t* p = c2r_.writePtr(n);
    ssize_t r = recv(client_.get(), p, n, 0);
    if (r > 0) {
        c2r_.commit(static_cast<size_t>(r));
        clientHup_ = false;
        if (state_ == State::Greeting || state_ == State::Auth || state_ == State::Request) parseHandshake();
    } else if (r == 0) {
        clientEof_ = true;
        if (state_ == State::Greeting || state_ == State::Auth || state_ == State::Request) {
            log("client disconnected before the connection was established");
            close();
        }
    } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return;
    } else if (peerGone(errno)) {
        log("ERROR: client connection reset");
        clientEof_ = true;
        clientWriteBroken();
    } else {
        log("ERROR: reading from client: %s", std::strerror(errno));
        close();
    }
}

void Session::readRemote() {
    if (state_ != State::Relay || remoteEof_ || clientWrShut_) return;
    if (r2c_.space() == 0) return;
    size_t n;
    uint8_t* p = r2c_.writePtr(n);
    ssize_t r = recv(remote_.get(), p, n, 0);
    if (r > 0) {
        r2c_.commit(static_cast<size_t>(r));
        remoteHup_ = false;
    } else if (r == 0) {
        remoteEof_ = true;
    } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return;
    } else if (peerGone(errno)) {
        log("ERROR: connection to %s reset by peer", target_.c_str());
        remoteEof_ = true;
        remoteWriteBroken();
    } else {
        log("ERROR: reading from %s: %s", target_.c_str(), std::strerror(errno));
        close();
    }
}

void Session::parseHandshake() {
    if (state_ == State::Greeting) {
        auto g = socks5::parseGreeting(c2r_.readPtr(), c2r_.size());
        if (g.status == socks5::Status::NeedMore) return;
        if (g.status == socks5::Status::Malformed) {
            log("ERROR: protocol violation in greeting (not SOCKS5?)");
            return close();
        }
        c2r_.consume(g.consumed);
        bool authConfigured = !credentials_.empty();
        uint8_t method = socks5::kAuthNoAcceptable;
        if (authConfigured) {
            if (g.passwordOffered) method = socks5::kAuthPassword;
        } else if (g.noAuthOffered) {
            method = socks5::kAuthNone;
        }
        if (method == socks5::kAuthNoAcceptable) {
            log(authConfigured ? "ERROR: client does not offer the username/password method"
                               : "ERROR: client does not offer the no-authentication method");
            c2r_.clear();
            r2c_.clear();
            auto msg = socks5::makeMethodReply(socks5::kAuthNoAcceptable);
            r2c_.append(msg.data(), msg.size());
            state_ = State::Failing;
            failDeadline_ = Clock::now() + kFailTimeout;
            armDeadline();
            return;
        }
        auto msg = socks5::makeMethodReply(method);
        r2c_.append(msg.data(), msg.size());
        state_ = method == socks5::kAuthPassword ? State::Auth : State::Request;
    }

    if (state_ == State::Auth) {
        auto a = socks5::parseAuthRequest(c2r_.readPtr(), c2r_.size());
        if (a.status == socks5::Status::NeedMore) return;
        if (a.status == socks5::Status::Malformed) {
            log("ERROR: protocol violation in authentication request");
            return close();
        }
        c2r_.consume(a.consumed);
        bool ok = credentials_.verify(a.username, a.password);
        auto msg = socks5::makeAuthReply(ok);
        if (!ok) {
            log("ERROR: authentication failed for user '%s'", printable(a.username).c_str());
            c2r_.clear();
            r2c_.append(msg.data(), msg.size());
            state_ = State::Failing;
            failDeadline_ = Clock::now() + kFailTimeout;
            armDeadline();
            return;
        }
        log("authenticated as '%s'", printable(a.username).c_str());
        r2c_.append(msg.data(), msg.size());
        state_ = State::Request;
    }

    if (state_ == State::Request) {
        auto r = socks5::parseRequest(c2r_.readPtr(), c2r_.size());
        if (r.status == socks5::Status::NeedMore) return;
        if (r.status == socks5::Status::Malformed) {
            log("ERROR: protocol violation in request");
            return close();
        }
        if (r.status == socks5::Status::Reject) {
            return fail(r.replyCode, r.replyCode == socks5::kRepCmdNotSupported
                                         ? "unsupported command (only CONNECT is supported)"
                                         : "unsupported address type (only IPv4 and domain names)");
        }

        c2r_.consume(r.consumed);
        port_ = r.port;
        if (r.isDomain) {
            host_ = r.host;
            target_ = host_ + ":" + std::to_string(port_);
            startResolve();
        } else {
            addrs_.assign(1, r.addr);
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &r.addr, ip, sizeof ip);
            target_ = std::string(ip) + ":" + std::to_string(port_);
            nextAddr_ = 0;
            connectNext(ECONNREFUSED);
        }
    }
}

void Session::startResolve() {
    bool sent = dns_.resolve(
        host_, [this](std::vector<in_addr> addrs) { onResolved(std::move(addrs)); }, dnsId_);
    if (!sent) return fail(socks5::kRepHostUnreachable, "cannot start resolving " + host_);
    dnsPending_ = true;
    state_ = State::Resolving;
    stateDeadline_ = Clock::now() + kDnsTimeout;
    armDeadline();
}

void Session::onResolved(std::vector<in_addr> addrs) {
    if (closed_) return;
    dnsPending_ = false;
    if (addrs.empty()) return fail(socks5::kRepHostUnreachable, "cannot resolve " + host_);
    addrs_ = std::move(addrs);
    nextAddr_ = 0;
    connectNext(EHOSTUNREACH);
}

void Session::connectNext(int lastErr) {
    while (nextAddr_ < addrs_.size()) {
        in_addr a = addrs_[nextAddr_++];
        FileDescriptor fd(socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
        if (!fd.valid()) {
            lastErr = errno;
            break;
        }
        sockaddr_in sa{};
        sa.sin_family = AF_INET;
        sa.sin_addr = a;
        sa.sin_port = htons(port_);
        int r = connect(fd.get(), reinterpret_cast<sockaddr*>(&sa), sizeof sa);
        if (r < 0 && errno != EINPROGRESS) {
            lastErr = errno;
            continue;
        }
        setNoDelay(fd.get());
        remote_ = std::move(fd);
        state_ = State::Connecting;
        stateDeadline_ = Clock::now() + kConnectTimeout;
        armDeadline();
        if (r == 0) onConnected();
        else updateInterest();
        return;
    }
    fail(socks5::replyForErrno(lastErr),
         "cannot connect to " + target_ + ": " + std::strerror(lastErr));
}

void Session::onConnectResult() {
    int err = 0;
    socklen_t l = sizeof err;
    if (getsockopt(remote_.get(), SOL_SOCKET, SO_ERROR, &err, &l) < 0) err = errno;
    if (err != 0) {
        closeRemote();
        connectNext(err);
        return;
    }
    onConnected();
}

void Session::onConnected() {
    sockaddr_in bound{};
    socklen_t l = sizeof bound;
    if (getsockname(remote_.get(), reinterpret_cast<sockaddr*>(&bound), &l) < 0) {
        int err = errno;
        closeRemote();
        return fail(socks5::kRepGeneralFailure, "getsockname for " + target_ + ": " + std::strerror(err));
    }
    if (!clientWrShut_) {
        auto msg = socks5::makeReply(socks5::kRepSucceeded, &bound);
        r2c_.append(msg.data(), msg.size());
    }
    state_ = State::Relay;

    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addrs_[nextAddr_ - 1], ip, sizeof ip);
    log("connected to %s (%s:%u)", target_.c_str(), ip, port_);
    progress();
}

void Session::flush(int fd, Buffer& buf, bool toClient) {
    ssize_t r = send(fd, buf.readPtr(), buf.size(), MSG_NOSIGNAL);
    if (r > 0) {
        buf.consume(static_cast<size_t>(r));
        return;
    }
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
    int err = errno;
    if (peerGone(err)) {
        if (toClient) {
            log("ERROR: sending to client: %s", std::strerror(err));
            clientWriteBroken();
        } else {
            log("ERROR: sending to %s: %s", target_.c_str(), std::strerror(err));
            remoteWriteBroken();
        }
        return;
    }
    log("ERROR: sending data: %s", std::strerror(err));
    close();
}

void Session::progress() {
    if (closed_) return;
    if (!r2c_.empty()) {
        flush(client_.get(), r2c_, true);
        if (closed_) return;
    }
    if (state_ == State::Relay && !c2r_.empty()) {
        flush(remote_.get(), c2r_, false);
        if (closed_) return;
    }
    if (clientHup_ && !clientEof_ && c2r_.space() > 0) {
        readClient();
        if (closed_) return;
        if (clientHup_ && !clientEof_) clientEof_ = true;
        clientHup_ = false;
    }
    if (remoteHup_ && !remoteEof_ && r2c_.space() > 0) {
        readRemote();
        if (closed_) return;
        if (remoteHup_ && !remoteEof_) remoteEof_ = true;
        remoteHup_ = false;
    }

    if (state_ == State::Failing) {
        if (r2c_.empty()) close();
        else if (Clock::now() >= failDeadline_) {
            log("ERROR: timed out while sending failure reply");
            close();
        } else updateInterest();
        return;
    }
    if (state_ == State::Relay) {
        if (clientEof_ && c2r_.empty() && !remoteWrShut_) {
            if (shutdown(remote_.get(), SHUT_WR) < 0 && errno != ENOTCONN && errno != EINVAL) {
                log("ERROR: shutdown write to %s: %s", target_.c_str(), std::strerror(errno));
                remoteWriteBroken();
            } else {
                remoteWrShut_ = true;
            }
        }
        if (remoteEof_ && r2c_.empty() && !clientWrShut_) {
            if (shutdown(client_.get(), SHUT_WR) < 0 && errno != ENOTCONN && errno != EINVAL) {
                log("ERROR: shutdown write to client: %s", std::strerror(errno));
                clientWriteBroken();
            } else {
                clientWrShut_ = true;
            }
        }
        if (remoteWrShut_ && clientWrShut_) return close();
    }
    updateInterest();
}

void Session::updateInterest() {
    uint32_t cm = 0, rm = 0;
    const bool clientReadable = !clientEof_ && !remoteWrShut_ && c2r_.space() > 0;
    const bool remoteReadable = !remoteEof_ && !clientWrShut_ && r2c_.space() > 0;
    switch (state_) {
        case State::Failing:
            break;
        case State::Greeting:
        case State::Auth:
        case State::Request:
        case State::Resolving:
            if (clientReadable) cm |= EPOLLIN;
            break;
        case State::Connecting:
            if (clientReadable) cm |= EPOLLIN;
            rm |= EPOLLOUT;
            break;
        case State::Relay:
            if (clientReadable) cm |= EPOLLIN;
            if (remoteReadable) rm |= EPOLLIN;
            if (!c2r_.empty()) rm |= EPOLLOUT;
            break;
    }
    if (!r2c_.empty()) cm |= EPOLLOUT;

    if (clientHup_ && !clientEof_ && c2r_.space() == 0 && r2c_.empty()) {
        clientEof_ = true;
        clientHup_ = false;
        cm &= ~static_cast<uint32_t>(EPOLLIN);
    }
    if (remoteHup_ && !remoteEof_ && r2c_.space() == 0 && c2r_.empty()) {
        remoteEof_ = true;
        remoteHup_ = false;
        rm &= ~static_cast<uint32_t>(EPOLLIN);
    }

    if (cm != 0) cm |= EPOLLET;
    if (rm != 0) rm |= EPOLLET;
    bool ok = clientWatch_.set(client_.get(), cm);
    if (ok && remote_.valid()) ok = remoteWatch_.set(remote_.get(), rm);
    if (!ok) {
        log("ERROR: epoll_ctl: %s", std::strerror(errno));
        close();
    }
}

int Session::timeoutMs() const {
    if (closed_) return -1;
    Clock::time_point deadline;
    if (state_ == State::Failing) deadline = failDeadline_;
    else if (state_ == State::Greeting || state_ == State::Auth || state_ == State::Request ||
             state_ == State::Resolving || state_ == State::Connecting) deadline = stateDeadline_;
    else return -1;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    return ms <= 0 ? 0 : static_cast<int>(ms);
}

void Session::onTimeout() {
    if (closed_) return;
    if (state_ == State::Failing) {
        log("ERROR: timed out while sending failure reply");
        close();
        return;
    }
    if (state_ == State::Connecting) {
        closeRemote();
        fail(socks5::kRepHostUnreachable, "connection attempt timed out for " + target_);
    } else if (state_ == State::Resolving) {
        fail(socks5::kRepHostUnreachable, "DNS resolution timed out for " + host_);
    } else if (state_ == State::Greeting || state_ == State::Auth || state_ == State::Request) {
        fail(socks5::kRepGeneralFailure, "timed out during SOCKS handshake");
    }
}