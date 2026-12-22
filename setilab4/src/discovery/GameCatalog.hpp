#pragma once
// Единый каталог игр из двух источников (multicast в LAN и сервер курса). Записи ключуются
// по (game_name, endpoint MASTER) и устаревают независимо через 3000 мс без обновлений.
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/Clock.hpp"
#include "core/Endpoint.hpp"
#include "core/GameConfig.hpp"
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
    explicit GameCatalog(const IClock& clock, Millis ttl = Millis(3000)) : clock_(clock), ttl_(ttl) {}

    // Обновить/добавить запись; дубликаты из разных источников и интерфейсов не создают новых строк.
    void update(const proto::GameAnnouncementDto& a, const Endpoint& from, GameSource source);
    void prune();
    // Список для интерфейса: порядок стабилен (по имени, затем по адресу).
    std::vector<GameInfo> list() const;
    std::optional<GameInfo> find(const std::string& name, const Endpoint& master) const;
    // Другие объявленные игры с тем же именем (восстановление после отказа MASTER).
    std::vector<GameInfo> findByName(const std::string& name) const;

private:
    struct Entry {
        GameInfo info;
        TimePoint lastSeen;
    };
    const IClock& clock_;
    Millis ttl_;
    std::map<std::pair<std::string, Endpoint>, Entry> entries_;
};

}  // namespace snakes
