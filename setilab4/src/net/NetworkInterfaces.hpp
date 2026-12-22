#pragma once
#include <cstdint>
#include <vector>

namespace snakes {

struct LocalInterface {
    std::uint32_t ip;  // host byte order
    bool multicast;
    bool loopback;
};

// Все IPv4-адреса интерфейсов, которые подняты (IFF_UP).
std::vector<LocalInterface> listLocalInterfaces();

}  // namespace snakes
