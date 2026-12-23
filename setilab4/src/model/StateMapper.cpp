#include "model/StateMapper.hpp"

#include <limits>
#include <set>

#include "core/Utf8.hpp"

namespace snakes {

using proto::Coord;

namespace {
int sign(int v) { return (v > 0) - (v < 0); }
}

proto::SnakeDto StateMapper::snakeToDto(const Snake& s, const Field& field) {
    proto::SnakeDto d;
    d.playerId = s.ownerId();
    d.headDirection = s.direction();
    const auto& cells = s.cells();
    d.points.push_back({cells.front().x, cells.front().y});
    int segX = 0, segY = 0;
    for (std::size_t i = 1; i < cells.size(); ++i) {
        Point step = field.neighbourDelta(cells[i - 1], cells[i]);
        bool sameDirection = (segX != 0 || segY != 0) && sign(segX) == step.x && sign(segY) == step.y;
        if (!sameDirection && (segX != 0 || segY != 0)) {
            d.points.push_back({segX, segY});
            segX = segY = 0;
        }
        segX += step.x;
        segY += step.y;
    }
    if (segX != 0 || segY != 0) d.points.push_back({segX, segY});
    return d;
}

std::optional<Snake> StateMapper::snakeFromDto(const proto::SnakeDto& dto, const Field& field) {
    if (dto.points.empty()) return std::nullopt;
    std::deque<Point> cells;
    Point cur = field.wrap({dto.points[0].x, dto.points[0].y});
    cells.push_back(cur);
    for (std::size_t i = 1; i < dto.points.size(); ++i) {
        int dx = dto.points[i].x, dy = dto.points[i].y;
        if ((dx == 0) == (dy == 0)) return std::nullopt;
        int steps = std::abs(dx) + std::abs(dy);
        if (steps > kMaxSnakeLength) return std::nullopt;
        Point unit{sign(dx), sign(dy)};
        for (int k = 0; k < steps; ++k) {
            cur = field.wrap({cur.x + unit.x, cur.y + unit.y});
            cells.push_back(cur);
            if (int(cells.size()) > kMaxSnakeLength) return std::nullopt;
        }
    }
    if (int(cells.size()) < kMinSnakeLength) return std::nullopt;
    std::set<Point> unique(cells.begin(), cells.end());
    if (unique.size() != cells.size()) return std::nullopt;  // тело само себя пересекает
    if (field.step(cells[0], dto.headDirection) == cells[1]) return std::nullopt;
    return Snake(dto.playerId, std::move(cells), dto.headDirection);
}

proto::GamePlayerDto StateMapper::playerToDto(const Participant& p, bool withEndpoint) {
    proto::GamePlayerDto d;
    d.name = p.name;
    d.id = p.id;
    if (withEndpoint && p.endpoint.isSet()) {
        d.ipAddress = p.endpoint.ipString();
        d.port = p.endpoint.port;
    }
    d.role = p.role;
    d.type = p.type;
    d.score = p.score;
    d.status = p.status;
    return d;
}

proto::GameStateDto StateMapper::toDto(const ModelSnapshot& snap, std::int32_t senderId) {
    proto::GameStateDto d;
    d.stateOrder = snap.stateOrder;
    d.nextPlayerId = snap.nextPlayerId;
    Field field(snap.config.width, snap.config.height);
    for (const Snake& s : snap.snakes) d.snakes.push_back(snakeToDto(s, field));
    for (const Point& f : snap.foods) d.foods.push_back({f.x, f.y});
    for (const Participant& p : snap.participants) d.players.push_back(playerToDto(p, p.id != senderId));
    return d;
}

std::optional<ModelSnapshot> StateMapper::fromDto(const proto::GameStateDto& dto, const std::string& gameName,
                                                  const GameConfig& config, const Endpoint& masterEndpoint,
                                                  std::string* why) {
    auto fail = [&](const char* m) -> std::optional<ModelSnapshot> {
        if (why) *why = m;
        return std::nullopt;
    };
    if (!config.validate()) return fail("некорректная конфигурация");
    if (dto.stateOrder < 0) return fail("state_order < 0");
    if (dto.players.empty() || int(dto.players.size()) > kMaxParticipants) return fail("число участников вне 1..6");

    ModelSnapshot snap;
    snap.gameName = gameName;
    snap.config = config;
    snap.stateOrder = dto.stateOrder;
    snap.nextPlayerId = dto.nextPlayerId;

    std::set<std::int32_t> ids;
    int masters = 0, deputies = 0, playing = 0;
    std::int32_t maxId = 0;
    for (const auto& p : dto.players) {
        if (p.id <= 0 || p.id == std::numeric_limits<std::int32_t>::max()) return fail("некорректный id игрока");
        if (!ids.insert(p.id).second) return fail("повторяющийся id игрока");
        if (p.name.empty() || p.name.size() > kMaxPlayerNameBytes || !isValidUtf8(p.name))
            return fail("некорректное имя игрока");
        if (p.score < 0) return fail("отрицательные очки");
        Participant part;
        part.id = p.id;
        part.name = p.name;
        part.role = p.role;
        part.type = p.type;
        part.score = p.score;
        part.status = p.status;
        if (p.role == NodeRole::Master) {
            ++masters;
            part.endpoint = masterEndpoint;
        } else {
            if (p.role == NodeRole::Deputy) ++deputies;
            if (p.ipAddress || p.port) {
                if (!p.ipAddress || !p.port) return fail("неполный адрес игрока");
                auto ip = Endpoint::parseIp(*p.ipAddress);
                if (!ip || *p.port < 1 || *p.port > 65535) return fail("некорректный адрес игрока");
                part.endpoint = {*ip, std::uint16_t(*p.port)};
            }
        }
        if (p.status == PlayerStatus::Playing) ++playing;
        maxId = std::max(maxId, p.id);
        snap.participants.push_back(std::move(part));
    }
    if (masters != 1) return fail("в игре должен быть ровно один MASTER");
    if (deputies > 1) return fail("в игре не более одного DEPUTY");
    if (int(dto.players.size()) >= 2 && deputies != 1) return fail("при двух и более участниках нужен ровно один DEPUTY");
    if (dto.nextPlayerId <= maxId) return fail("next_player_id не выше выданных id");

    Field field(config.width, config.height);
    if (int(dto.snakes.size()) > kMaxSnakes || int(dto.snakes.size()) != playing) return fail("число змеек не совпадает с играющими");
    std::set<Point> used;
    std::set<std::int32_t> owners;
    for (const auto& sd : dto.snakes) {
        const proto::GamePlayerDto* owner = nullptr;
        for (const auto& p : dto.players) if (p.id == sd.playerId) owner = &p;
        if (!owner || owner->status != PlayerStatus::Playing) return fail("змейка без играющего владельца");
        if (!owners.insert(sd.playerId).second) return fail("у игрока несколько змеек");
        auto snake = snakeFromDto(sd, field);
        if (!snake) return fail("некорректная змейка");
        for (const Point& c : snake->cells())
            if (!used.insert(c).second) return fail("змейки пересекаются");
        snap.snakes.push_back(std::move(*snake));
    }
    if (int(dto.foods.size()) > config.foodStatic + kMaxSnakes) return fail("еды больше допустимого");
    std::set<Point> foods;
    for (const Coord& c : dto.foods) {
        Point p = field.wrap({c.x, c.y});
        if (used.count(p) || !foods.insert(p).second) return fail("еда на занятой клетке");
    }
    snap.foods.assign(foods.begin(), foods.end());
    return snap;
}

proto::GameAnnouncementDto StateMapper::announcement(const GameModel& model) {
    proto::GameAnnouncementDto a;
    for (const auto& [id, p] : model.participants()) a.players.push_back(playerToDto(p, false));
    a.config = model.config();
    a.canJoin = model.canAcceptPlayer();
    a.gameName = model.name();
    return a;
}

bool StateMapper::validAnnouncement(const proto::GameAnnouncementDto& a) {
    if (a.gameName.empty() || a.gameName.size() > kMaxGameNameBytes) return false;
    if (!a.config.validate()) return false;
    if (int(a.players.size()) > kMaxParticipants) return false;
    if (!isValidUtf8(a.gameName)) return false;
    for (const auto& p : a.players)
        if (p.name.empty() || p.name.size() > kMaxPlayerNameBytes || !isValidUtf8(p.name)) return false;
    return true;
}

}