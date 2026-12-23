#include "net/NetworkInterfaces.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

#include "core/Types.hpp"

namespace snakes {

    std::vector<LocalInterface> listLocalInterfaces() {
        std::vector<LocalInterface> result;
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0) return result;

        int probe = ::socket(AF_INET, SOCK_DGRAM, 0);
        for (ifaddrs* it = list; it; it = it->ifa_next) {
            if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
            if (!(it->ifa_flags & IFF_UP)) continue;
            auto* sin = reinterpret_cast<sockaddr_in*>(it->ifa_addr);
            const bool loopback = (it->ifa_flags & IFF_LOOPBACK) != 0;
            const bool mcast = ((it->ifa_flags & IFF_MULTICAST) != 0) || !loopback;
            LocalInterface iface;
            iface.ip = ntohl(sin->sin_addr.s_addr);
            iface.multicast = mcast;
            iface.loopback = loopback;
            iface.name = it->ifa_name ? it->ifa_name : "";
            iface.mtu = 1500;
            if (probe >= 0 && it->ifa_name) {
                ifreq ifr{};
                std::strncpy(ifr.ifr_name, it->ifa_name, IFNAMSIZ - 1);
                if (ioctl(probe, SIOCGIFMTU, &ifr) == 0 && ifr.ifr_mtu > 0) iface.mtu = ifr.ifr_mtu;
            }
            result.push_back(std::move(iface));
        }
        if (probe >= 0) ::close(probe);
        freeifaddrs(list);
        return result;
    }

    std::size_t maxUdpPayloadForMtu(int mtu) {
        constexpr int kIpUdp = 28;
        if (mtu <= kIpUdp) return 0;
        const std::size_t payload = static_cast<std::size_t>(mtu - kIpUdp);
        return std::min(payload, kMaxDatagramBytes);
    }

    int minUsableMtu() {
        int minMtu = 0;
        for (const auto& i : listLocalInterfaces()) {
            if (i.loopback) continue;
            if (minMtu == 0 || i.mtu < minMtu) minMtu = i.mtu;
        }
        return minMtu > 0 ? minMtu : 1500;
    }

}