#include "core/Types.hpp"
#include "discovery/DiscoveryService.hpp"

namespace snakes {

void DiscoveryService::tick() {
    catalog_.prune();
    const TimePoint now = clock_.now();
    if (lastDiscover_ && now - *lastDiscover_ < Millis(timing::kDiscoverPeriodMs)) return;
    auto server = server_();
    if (!server) return;
    lastDiscover_ = now;
    messenger_.sendDatagram(*server, proto::DiscoverMsg{});
}

void DiscoveryService::onAnnouncement(const Endpoint& from, const proto::GameAnnouncementDto& game) {
    auto server = server_();
    const bool fromServer = server && *server == from;
    catalog_.update(game, from, fromServer ? GameSource::CourseServer : GameSource::LocalNetwork);
    (fromServer ? lastServerHeard_ : lastLocalHeard_) = clock_.now();
}

bool DiscoveryService::serverAlive() const {
    return lastServerHeard_ && clock_.now() - *lastServerHeard_ < Millis(timing::kServerHeardWindowMs);
}

bool DiscoveryService::localAlive() const {
    return lastLocalHeard_ && clock_.now() - *lastLocalHeard_ < Millis(timing::kServerHeardWindowMs);
}

}
