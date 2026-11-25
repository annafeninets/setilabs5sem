#include "epoll.hpp"

#include <cerrno>
#include <system_error>

namespace {
    constexpr int kMaxEvents = 256;

    [[noreturn]] void fail(const char* what) {
        throw std::system_error(errno, std::generic_category(), what);
    }
}

Epoll::Epoll() : fd_(epoll_create1(EPOLL_CLOEXEC)) {
    if (!fd_.valid()) fail("epoll_create1");
}

bool Epoll::add(int fd, uint32_t events, EventHandler* handler) {
    epoll_event ev{};
    ev.events = events;
    ev.data.ptr = handler;
    return epoll_ctl(fd_.get(), EPOLL_CTL_ADD, fd, &ev) == 0;
}

bool Epoll::modify(int fd, uint32_t events, EventHandler* handler) {
    epoll_event ev{};
    ev.events = events;
    ev.data.ptr = handler;
    return epoll_ctl(fd_.get(), EPOLL_CTL_MOD, fd, &ev) == 0;
}

bool Epoll::remove(int fd) { return epoll_ctl(fd_.get(), EPOLL_CTL_DEL, fd, nullptr) == 0; }

void Epoll::poll(int timeoutMs) {
    epoll_event evs[kMaxEvents];
    int n = epoll_wait(fd_.get(), evs, kMaxEvents, timeoutMs);
    if (n < 0) {
        if (errno == EINTR) return;
        fail("epoll_wait");
    }
    for (int i = 0; i < n; ++i) {
        static_cast<EventHandler*>(evs[i].data.ptr)->onEvent(evs[i].events);
    }
}

bool Watch::set(int fd, uint32_t mask) {
    bool ok = true;
    if (registered_ && fd != fd_) ok = remove();
    fd_ = fd;
    if (mask == 0) return remove() && ok;
    if (!registered_) {
        if (!epoll_.add(fd, mask, &handler_)) return false;
        registered_ = true;
        mask_ = mask;
    } else if (mask != mask_) {
        if (!epoll_.modify(fd, mask, &handler_)) return false;
        mask_ = mask;
    }
    return ok;
}

bool Watch::remove() {
    bool ok = true;
    if (registered_) ok = epoll_.remove(fd_);
    registered_ = false;
    mask_ = 0;
    return ok;
}