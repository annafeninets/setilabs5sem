#pragma once

#include <cstddef>
#include <cstdarg>
#include <string>

#include "epoll.hpp"
#include "fd.hpp"

class Logger : public EventHandler {
public:
    explicit Logger(Epoll& epoll);

    void print(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    void vprint(const char* fmt, va_list ap);

    void onEvent(uint32_t events) override;

private:
    bool writable() const;
    void drain();
    void updateWatch();

    Epoll& epoll_;
    Watch watch_;
    FileDescriptor own_;
    int fd_;
    std::string pending_;
    size_t dropped_ = 0;
    bool broken_ = false;
};