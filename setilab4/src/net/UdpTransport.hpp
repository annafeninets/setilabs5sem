#pragma once
#include <set>
#include <string>
#include <vector>

#include "net/ITransport.hpp"

namespace snakes {

// Два UDP-сокета по заданию:
//  * multicast-сокет только принимает группу 239.192.0.4:9193 на всех интерфейсах с поддержкой multicast;
//  * игровой сокет (порт выбирает ОС) отправляет всё, включая multicast, и принимает unicast.
class UdpTransport final : public ITransport {
public:
    static constexpr std::uint16_t kMulticastPort = 9193;
    static constexpr const char* kMulticastGroup = "239.192.0.4";

    UdpTransport();
    ~UdpTransport() override;
    UdpTransport(const UdpTransport&) = delete;
    UdpTransport& operator=(const UdpTransport&) = delete;

    int gameFd() const { return gameFd_; }
    int multicastFd() const { return mcastFd_; }  // -1, если multicast недоступен (игра остаётся рабочей)
    std::uint16_t localPort() const { return localPort_; }
    bool multicastAvailable() const { return mcastFd_ >= 0 && !joinedInterfaces_.empty(); }

    void sendTo(const Endpoint& to, const std::string& datagram) override;
    void sendMulticast(const std::string& datagram) override;
    bool isSelf(const Endpoint& ep) const override;

    struct Received {
        Endpoint from;
        std::string data;
        bool viaMulticast;
    };
    // Читает всё, что накопилось в сокете (не блокируется).
    void receiveAll(bool multicastSocket, std::vector<Received>& out);

    // Пересчитать интерфейсы: подписаться на группу на новых; ошибка одного интерфейса не мешает остальным.
    void refreshInterfaces();

private:
    int gameFd_ = -1;
    int mcastFd_ = -1;
    std::uint16_t localPort_ = 0;
    std::set<std::uint32_t> joinedInterfaces_;  // адреса интерфейсов, на которых принимается группа
    std::set<std::uint32_t> sendInterfaces_;
    std::set<std::uint32_t> localAddresses_;
};

}  // namespace snakes
