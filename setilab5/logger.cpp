#include "logger.hpp"

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>

namespace {
constexpr int kStderrFd = STDERR_FILENO;
constexpr const char* kStderrPath = "/proc/self/fd/2";
constexpr size_t kMaxLine = 1024;
constexpr size_t kMaxBacklog = 64 * 1024;
constexpr size_t kWriteChunk = 512;
}

Logger::Logger(Epoll& epoll)
    : epoll_(epoll),
      watch_(epoll, *this),
      own_(open(kStderrPath, O_WRONLY | O_APPEND | O_NONBLOCK | O_CLOEXEC)),
      fd_(own_.valid() ? own_.get() : -1) {
    if (!own_.valid()) broken_ = true;
}

void Logger::print(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprint(fmt, ap);
    va_end(ap);
}

void Logger::vprint(const char* fmt, va_list ap) {
    if (broken_) return;
    char line[kMaxLine];
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    if (n < 0) return;
    size_t len = static_cast<size_t>(n);
    if (len > sizeof line - 2) len = sizeof line - 2;
    line[len++] = '\n';

    if (pending_.size() + len > kMaxBacklog) {
        ++dropped_;
        return;
    }
    pending_.append(line, len);
    drain();
}

bool Logger::writable() const {
    if (fd_ < 0) return false;
    if (own_.valid()) return true;
    pollfd p{};
    p.fd = fd_;
    p.events = POLLOUT;
    return poll(&p, 1, 0) > 0 && (p.revents & POLLOUT);
}

void Logger::drain() {
    while (!pending_.empty() && !broken_) {
        if (!writable()) break;
        size_t chunk = pending_.size() < kWriteChunk ? pending_.size() : kWriteChunk;
        ssize_t r = write(fd_, pending_.data(), chunk);
        if (r > 0) {
            pending_.erase(0, static_cast<size_t>(r));
            continue;
        }
        if (r < 0 && (errno == EINTR)) continue;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        broken_ = true;
        pending_.clear();
    }
    if (pending_.empty() && dropped_ > 0 && !broken_) {
        char note[64];
        int n = snprintf(note, sizeof note, "WARNING: %zu log messages dropped (stderr is blocked)\n", dropped_);
        dropped_ = 0;
        if (n > 0) {
            pending_.append(note, static_cast<size_t>(n));
            drain();
            return;
        }
    }
    updateWatch();
}

void Logger::updateWatch() {
    if (broken_ || pending_.empty() || fd_ < 0) {
        if (!watch_.set(fd_ < 0 ? -1 : fd_, 0) && !broken_) {
            broken_ = true;
            pending_.clear();
        }
        return;
    }
    if (!watch_.set(fd_, EPOLLOUT)) {
        broken_ = true;
        pending_.clear();
    }
}

void Logger::onEvent(uint32_t) { drain(); }