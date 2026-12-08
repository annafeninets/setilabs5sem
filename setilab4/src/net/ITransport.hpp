#pragma once
#include <string>

#include "core/Endpoint.hpp"

namespace snakes {

    class ITransport {
    public:
        virtual ~ITransport() = default;
        virtual void sendTo(const Endpoint& to, const std::string& datagram) = 0;
        virtual void sendMulticast(const std::string& datagram) = 0;
        virtual bool isSelf(const Endpoint& ep) const = 0;
        virtual Endpoint localEndpoint() const { return {}; }
    };

}
