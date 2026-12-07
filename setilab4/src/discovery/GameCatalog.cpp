#include "discovery/GameCatalog.hpp"

namespace snakes {

std::int32_t GameCatalog::extractMasterId(const std::vector<proto::GamePlayerDto>& players) {
    for (const auto& p : players)
        if (p.role == NodeRole::Master) return p.id;
    return 0;
}

void GameCatalog::update(const proto::GameAnnouncementDto& a, const Endpoint& from, GameSource source) {
    const std::int32_t masterId = extractMasterId(a.players);
    const std::int32_t keyId = masterId > 0 ? masterId : -static_cast<std::int32_t>(from.port);

    GameInfo info;
    info.name = a.gameName;
    info.master = from;
    info.config = a.config;
    info.players = a.players;
    info.participants = int(a.players.size());
    info.snakes = 0;
    for (const auto& p : a.players)
        if (p.status == PlayerStatus::Playing) ++info.snakes;
    info.canJoin = a.canJoin;
    info.source = source;

    Key key{info.name, source, keyId};
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        it->second.info = std::move(info);
        it->second.lastSeen = clock_.now();
        it->second.masterId = masterId;
    } else {
        entries_.emplace(key, Entry{std::move(info), clock_.now(), masterId});
    }
}

void GameCatalog::prune() {
    const TimePoint now = clock_.now();
    for (auto it = entries_.begin(); it != entries_.end();)
        it = (now - it->second.lastSeen >= ttl_) ? entries_.erase(it) : std::next(it);
}

std::vector<GameInfo> GameCatalog::list() const {
    std::vector<GameInfo> out;
    out.reserve(entries_.size());
    for (const auto& [key, e] : entries_) out.push_back(e.info);
    return out;
}

std::optional<GameInfo> GameCatalog::find(const std::string& name, const Endpoint& master) const {
    for (const auto& [key, e] : entries_) {
        if (e.info.name == name && e.info.master == master) return e.info;
    }
    return std::nullopt;
}

std::vector<GameInfo> GameCatalog::findByName(const std::string& name) const {
    std::vector<GameInfo> out;
    for (const auto& [key, e] : entries_)
        if (e.info.name == name) out.push_back(e.info);
    return out;
}

}