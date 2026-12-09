#pragma once
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "core/Endpoint.hpp"

namespace snakes {

    class HostResolver {
    public:
        HostResolver(std::string host, std::uint16_t port);
        ~HostResolver();
        HostResolver(const HostResolver&) = delete;
        HostResolver& operator=(const HostResolver&) = delete;

        std::optional<Endpoint> current() const;
        const std::string& host() const { return host_; }

    private:
        struct Shared;
        std::string host_;
        std::shared_ptr<Shared> shared_;
        std::thread worker_;
    };

}