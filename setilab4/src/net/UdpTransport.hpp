#pragma once
#include <set>
#include <string>
#include <vector>

#include "core/Types.hpp"
#include "net/ITransport.hpp"

namespace snakes {

    class UdpTransport final : public ITransport {
    public:
        static constexpr std::uint16_t kMulticastPort = netcfg::kMulticastPort;
        static constexpr const char* kMulticastGroup = netcfg::kMulticastGroup;

        UdpTransport();
        ~UdpTransport() override;
        UdpTransport(const UdpTransport&) = delete;
        UdpTransport& operator=(const UdpTransport&) = delete;

        int gameFd() const { return gameFd_; }
        int multicastFd() const { return mcastFd_; }
        std::uint16_t localPort() const { return localPort_; }
        bool multicastAvailable() const { return mcastFd_ >= 0 && !joinedInterfaces_.empty(); }

        void sendTo(const Endpoint& to, const std::string& datagram) override;
        void sendMulticast(const std::string& datagram) override;
        bool isSelf(const Endpoint& ep) const override;
        Endpoint localEndpoint() const override;
        std::size_t maxDatagramBytes() const override { return maxDatagramBytes_; }
        int pathMtu() const override { return pathMtu_; }

        struct Received {
            Endpoint from;
            std::string data;
            bool viaMulticast;
        };
        void receiveAll(bool multicastSocket, std::vector<Received>& out);

        void refreshInterfaces();

    private:
        int gameFd_ = -1;
        int mcastFd_ = -1;
        std::uint16_t localPort_ = 0;
        std::set<std::uint32_t> joinedInterfaces_;
        std::set<std::uint32_t> sendInterfaces_;
        std::set<std::uint32_t> localAddresses_;
        int pathMtu_ = 1500;
        std::size_t maxDatagramBytes_ = kMaxDatagramBytes;
    };

}