#pragma once
#include <string>

#include "core/Endpoint.hpp"

namespace snakes {

// Исходящий канал датаграмм. Отделён интерфейсом, чтобы протокольная логика тестировалась без сокетов.
class ITransport {
public:
    virtual ~ITransport() = default;
    virtual void sendTo(const Endpoint& to, const std::string& datagram) = 0;
    // Multicast-рассылка 239.192.0.4:9193 через все интерфейсы с поддержкой multicast.
    virtual void sendMulticast(const std::string& datagram) = 0;
    // Принадлежит ли адрес этому узлу (для отметки «текущая игра» в списке).
    virtual bool isSelf(const Endpoint& ep) const = 0;
};

}  // namespace snakes
