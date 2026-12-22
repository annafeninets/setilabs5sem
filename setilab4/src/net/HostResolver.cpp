#include "net/HostResolver.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace snakes {

struct HostResolver::Shared {
    std::mutex mutex;
    std::condition_variable cv;
    bool stop = false;
    std::optional<Endpoint> result;
};

HostResolver::HostResolver(std::string host, std::uint16_t port) : host_(std::move(host)), shared_(std::make_shared<Shared>()) {
    // Поток владеет shared_ptr, поэтому спокойно переживает объект (если getaddrinfo завис при выходе).
    std::thread([shared = shared_, host = host_, port]() {
        for (;;) {
            std::optional<Endpoint> found;
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            addrinfo* res = nullptr;
            if (getaddrinfo(host.c_str(), nullptr, &hints, &res) == 0 && res) {
                auto* sin = reinterpret_cast<sockaddr_in*>(res->ai_addr);
                found = Endpoint{ntohl(sin->sin_addr.s_addr), port};
            }
            if (res) freeaddrinfo(res);
            std::unique_lock<std::mutex> lock(shared->mutex);
            if (shared->stop) return;
            if (found) shared->result = found;
            // успех — обновляем раз в минуту, неудача — пробуем снова через 3 с
            shared->cv.wait_for(lock, found ? std::chrono::seconds(60) : std::chrono::seconds(3),
                                [&] { return shared->stop; });
            if (shared->stop) return;
        }
    }).detach();
}

HostResolver::~HostResolver() {
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        shared_->stop = true;
    }
    shared_->cv.notify_all();
}

std::optional<Endpoint> HostResolver::current() const {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    return shared_->result;
}

}  // namespace snakes
