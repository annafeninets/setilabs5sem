#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace snakes {

// IPv4-адрес + UDP-порт (значение, без сокетной логики). ip хранится в host byte order.
struct Endpoint {
    std::uint32_t ip = 0;
    std::uint16_t port = 0;

    bool operator==(const Endpoint& o) const { return ip == o.ip && port == o.port; }
    bool operator!=(const Endpoint& o) const { return !(*this == o); }
    bool operator<(const Endpoint& o) const { return ip != o.ip ? ip < o.ip : port < o.port; }
    bool isSet() const { return port != 0; }

    std::string ipString() const;
    std::string toString() const;

    static Endpoint make(int a, int b, int c, int d, std::uint16_t port);
    // Строго «a.b.c.d», октеты 0..255 без ведущих нулей, не более 15 символов.
    static std::optional<std::uint32_t> parseIp(const std::string& s);
};

}  // namespace snakes
