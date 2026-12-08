#include "net/NetworkInterfaces.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

namespace snakes {

    std::vector<LocalInterface> listLocalInterfaces() {
        std::vector<LocalInterface> result;
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0) return result;
        for (ifaddrs* it = list; it; it = it->ifa_next) {
            if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
            if (!(it->ifa_flags & IFF_UP)) continue;
            auto* sin = reinterpret_cast<sockaddr_in*>(it->ifa_addr);
            const bool loopback = (it->ifa_flags & IFF_LOOPBACK) != 0;
            const bool mcast = ((it->ifa_flags & IFF_MULTICAST) != 0) || !loopback;
            result.push_back({ntohl(sin->sin_addr.s_addr), mcast, loopback});
        }
        freeifaddrs(list);
        return result;
    }

}
