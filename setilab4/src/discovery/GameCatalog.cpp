#include "discovery/GameCatalog.hpp"

namespace snakes {

    void GameCatalog::update(const proto::GameAnnouncementDto& a, const Endpoint& from, GameSource source) {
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

        Key key{info.name, from.ip, from.port};
        entries_[key] = Entry{std::move(info), clock_.now()};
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