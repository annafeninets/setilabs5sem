#pragma once
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "core/Clock.hpp"
#include "core/Endpoint.hpp"
#include "core/GameConfig.hpp"
#include "core/Types.hpp"
#include "proto/Messages.hpp"

namespace snakes {

enum class GameSource { LocalNetwork, CourseServer };

struct GameInfo {
    std::string name;
    Endpoint master;
    GameConfig config;
    std::vector<proto::GamePlayerDto> players;
    int participants = 0;
    int snakes = 0;
    bool canJoin = true;
    GameSource source = GameSource::LocalNetwork;
};

class GameCatalog {
public:
    explicit GameCatalog(const IClock& clock, Millis ttl = Millis(timing::kCatalogTtlMs))
        : clock_(clock), ttl_(ttl) {}

    void update(const proto::GameAnnouncementDto& a, const Endpoint& from, GameSource source);
    void prune();
    std::vector<GameInfo> list() const;
    std::optional<GameInfo> find(const std::string& name, const Endpoint& master) const;
    std::vector<GameInfo> findByName(const std::string& name) const;

private:
    struct Entry {
        GameInfo info;
        TimePoint lastSeen;
        std::int32_t masterId = 0;
    };
    using Key = std::tuple<std::string, GameSource, std::int32_t>;

    static std::int32_t extractMasterId(const std::vector<proto::GamePlayerDto>& players);

    const IClock& clock_;
    Millis ttl_;
    std::map<Key, Entry> entries_;
};

}
