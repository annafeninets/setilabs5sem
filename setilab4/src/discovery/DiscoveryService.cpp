#include "discovery/DiscoveryService.hpp"

namespace snakes {

void DiscoveryService::tick() {
    catalog_.prune();
    const TimePoint now = clock_.now();
    if (lastDiscover_ && now - *lastDiscover_ < Millis(1000)) return;
    auto server = server_();
    if (!server) return;  // DNS ещё не разрешён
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
    return lastServerHeard_ && clock_.now() - *lastServerHeard_ < Millis(5000);
}

bool DiscoveryService::localAlive() const {
    return lastLocalHeard_ && clock_.now() - *lastLocalHeard_ < Millis(5000);
}

}  // namespace snakes
