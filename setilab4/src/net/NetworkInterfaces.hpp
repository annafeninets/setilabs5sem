#pragma once
#include <cstdint>
#include <vector>

namespace snakes {

struct LocalInterface {
    std::uint32_t ip;
    bool multicast;
    bool loopback;
};

std::vector<LocalInterface> listLocalInterfaces();

}
