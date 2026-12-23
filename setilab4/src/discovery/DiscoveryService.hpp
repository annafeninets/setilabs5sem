#pragma once
#include <functional>
#include <optional>

#include "core/Clock.hpp"
#include "discovery/GameCatalog.hpp"
#include "net/ReliableMessenger.hpp"

namespace snakes {

class DiscoveryService {
public:
    using ServerProvider = std::function<std::optional<Endpoint>()>;

    DiscoveryService(ReliableMessenger& messenger, GameCatalog& catalog, const IClock& clock, ServerProvider server)
        : messenger_(messenger), catalog_(catalog), clock_(clock), server_(std::move(server)) {}

    void tick();
    void onAnnouncement(const Endpoint& from, const proto::GameAnnouncementDto& game);
    std::optional<Endpoint> serverEndpoint() const { return server_(); }
    bool serverAlive() const;
    bool localAlive() const;

private:
    ReliableMessenger& messenger_;
    GameCatalog& catalog_;
    const IClock& clock_;
    ServerProvider server_;
    std::optional<TimePoint> lastDiscover_;
    std::optional<TimePoint> lastServerHeard_;
    std::optional<TimePoint> lastLocalHeard_;
};

}
