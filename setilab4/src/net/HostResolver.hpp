#pragma once
// Асинхронное разрешение DNS-имени сервера курса в IPv4. Один фоновый поток на всё приложение
// (число потоков не зависит от числа игроков, игр и смен MASTER), интерфейс не блокируется.
#include <memory>
#include <optional>
#include <string>

#include "core/Endpoint.hpp"

namespace snakes {

class HostResolver {
public:
    HostResolver(std::string host, std::uint16_t port);
    ~HostResolver();
    HostResolver(const HostResolver&) = delete;
    HostResolver& operator=(const HostResolver&) = delete;

    // Последний успешно разрешённый адрес; nullopt, пока имя не разрешено.
    std::optional<Endpoint> current() const;
    const std::string& host() const { return host_; }

private:
    struct Shared;
    std::string host_;
    std::shared_ptr<Shared> shared_;
};

}  // namespace snakes
