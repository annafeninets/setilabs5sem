#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace snakes {

    struct LocalInterface {
        std::uint32_t ip = 0;
        bool multicast = false;
        bool loopback = false;
        int mtu = 1500;
        std::string name;
    };

    std::vector<LocalInterface> listLocalInterfaces();
    int minUsableMtu();
    std::size_t maxUdpPayloadForMtu(int mtu);

}
