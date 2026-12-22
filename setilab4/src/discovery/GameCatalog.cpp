#include "discovery/GameCatalog.hpp"

namespace snakes {

void GameCatalog::update(const proto::GameAnnouncementDto& a, const Endpoint& from, GameSource source) {
    GameInfo info;
    info.name = a.gameName;
    info.master = from;
    info.config = a.config;
    info.players = a.players;
    info.participants = int(a.players.size());
    for (const auto& p : a.players) if (p.status == PlayerStatus::Playing) ++info.snakes;
    info.canJoin = a.canJoin;
    info.source = source;
    entries_[{info.name, from}] = Entry{std::move(info), clock_.now()};  // обновляется только эта запись
}

void GameCatalog::prune() {
    const TimePoint now = clock_.now();
    for (auto it = entries_.begin(); it != entries_.end();)
        it = (now - it->second.lastSeen >= ttl_) ? entries_.erase(it) : std::next(it);
}

std::vector<GameInfo> GameCatalog::list() const {
    std::vector<GameInfo> out;
    for (const auto& [key, e] : entries_) out.push_back(e.info);
    return out;
}

std::optional<GameInfo> GameCatalog::find(const std::string& name, const Endpoint& master) const {
    auto it = entries_.find({name, master});
    if (it == entries_.end()) return std::nullopt;
    return it->second.info;
}

std::vector<GameInfo> GameCatalog::findByName(const std::string& name) const {
    std::vector<GameInfo> out;
    for (const auto& [key, e] : entries_) if (key.first == name) out.push_back(e.info);
    return out;
}

}  // namespace snakes
