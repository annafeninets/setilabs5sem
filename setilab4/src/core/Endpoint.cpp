#include "core/Endpoint.hpp"

namespace snakes {

std::string Endpoint::ipString() const {
    return std::to_string((ip >> 24) & 255) + "." + std::to_string((ip >> 16) & 255) + "." +
           std::to_string((ip >> 8) & 255) + "." + std::to_string(ip & 255);
}

std::string Endpoint::toString() const { return ipString() + ":" + std::to_string(port); }

Endpoint Endpoint::make(int a, int b, int c, int d, std::uint16_t port) {
    Endpoint e;
    e.ip = (std::uint32_t(a) << 24) | (std::uint32_t(b) << 16) | (std::uint32_t(c) << 8) | std::uint32_t(d);
    e.port = port;
    return e;
}

std::optional<std::uint32_t> Endpoint::parseIp(const std::string& s) {
    if (s.empty() || s.size() > 15) return std::nullopt;
    std::uint32_t result = 0;
    int octets = 0;
    std::size_t i = 0;
    while (i <= s.size()) {
        std::size_t start = i;
        unsigned value = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            value = value * 10 + unsigned(s[i] - '0');
            if (value > 255) return std::nullopt;
            ++i;
        }
        std::size_t len = i - start;
        if (len == 0 || (len > 1 && s[start] == '0')) return std::nullopt;
        result = (result << 8) | value;
        ++octets;
        if (i == s.size()) break;
        if (s[i] != '.') return std::nullopt;
        ++i;
        if (i == s.size()) return std::nullopt;
    }
    if (octets != 4) return std::nullopt;
    return result;
}

}  // namespace snakes
