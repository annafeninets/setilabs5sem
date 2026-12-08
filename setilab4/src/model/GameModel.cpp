#include "model/GameModel.hpp"

#include <algorithm>
#include <limits>
#include <map>

namespace snakes {

GameModel::GameModel(std::string gameName, GameConfig config, IRandom& rng)
    : name_(std::move(gameName)), config_(config), field_(config.width, config.height), rng_(&rng) {}

GameModel GameModel::fromSnapshot(const ModelSnapshot& s, IRandom& rng) {
    GameModel m(s.gameName, s.config, rng);
    m.stateOrder_ = s.stateOrder;
    m.nextPlayerId_ = s.nextPlayerId;
    for (const auto& p : s.participants) m.participants_[p.id] = p;
    for (const auto& sn : s.snakes) m.snakes_.emplace(sn.ownerId(), sn);
    m.foods_.insert(s.foods.begin(), s.foods.end());
    return m;
}

ModelSnapshot GameModel::snapshot() const {
    ModelSnapshot s;
    s.gameName = name_;
    s.config = config_;
    s.stateOrder = stateOrder_;
    s.nextPlayerId = nextPlayerId_;
    for (const auto& [id, p] : participants_) s.participants.push_back(p);
    for (const auto& [id, sn] : snakes_) s.snakes.push_back(sn);
    s.foods.assign(foods_.begin(), foods_.end());
    return s;
}

const Participant* GameModel::find(std::int32_t id) const {
    auto it = participants_.find(id);
    return it == participants_.end() ? nullptr : &it->second;
}

const Participant* GameModel::findByRole(NodeRole role) const {
    for (const auto& [id, p] : participants_) if (p.role == role) return &p;
    return nullptr;
}

const Participant* GameModel::findByEndpoint(const Endpoint& ep) const {
    for (const auto& [id, p] : participants_) if (p.role != NodeRole::Master && p.endpoint == ep) return &p;
    return nullptr;
}

const Snake* GameModel::snakeOf(std::int32_t id) const {
    auto it = snakes_.find(id);
    return it == snakes_.end() ? nullptr : &it->second;
}

void GameModel::addScore(std::int32_t id, int delta) {
    auto it = participants_.find(id);
    if (it == participants_.end()) return;
    std::int64_t v = std::int64_t(it->second.score) + delta;
    it->second.score = std::int32_t(std::min<std::int64_t>(v, std::numeric_limits<std::int32_t>::max()));
}


namespace {
struct SpawnPlan { Point head; Point tail; Direction dir; };
}

static bool findSpawn(const Field& field, const std::map<std::int32_t, Snake>& snakes, const std::set<Point>& foods,
                      IRandom& rng, SpawnPlan& out) {
    const int w = field.width(), h = field.height();
    std::vector<char> occupied(std::size_t(w) * h, 0);
    for (const auto& [id, sn] : snakes)
        for (const Point& c : sn.cells()) occupied[std::size_t(field.index(c))] = 1;

    std::vector<int> centers(std::size_t(w) * h);
    for (int i = 0; i < w * h; ++i) centers[std::size_t(i)] = i;
    rng.shuffle(centers);

    for (int ci : centers) {
        Point c = field.fromIndex(ci);
        if (foods.count(c)) continue;
        bool free = true;
        for (int dy = -2; dy <= 2 && free; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                if (occupied[std::size_t(field.index({c.x + dx, c.y + dy}))]) { free = false; break; }
        if (!free) continue;
        std::vector<Direction> dirs = {Direction::Up, Direction::Down, Direction::Left, Direction::Right};
        rng.shuffle(dirs);
        for (Direction toTail : dirs) {
            Point tail = field.step(c, toTail);
            if (foods.count(tail)) continue;
            out = {c, tail, opposite(toTail)};
            return true;
        }
    }
    return false;
}

bool GameModel::canSpawnSnake() const {
    SpawnPlan plan;
    return findSpawn(field_, snakes_, foods_, *rng_, plan);
}

bool GameModel::canAcceptPlayer() const {
    return hasFreeParticipantSlot() && int(snakes_.size()) < kMaxSnakes && canSpawnSnake();
}

bool GameModel::spawnSnakeFor(std::int32_t id) {
    if (int(snakes_.size()) >= kMaxSnakes) return false;
    SpawnPlan plan;
    if (!findSpawn(field_, snakes_, foods_, *rng_, plan)) return false;
    snakes_.emplace(id, Snake(id, {plan.head, plan.tail}, plan.dir));
    return true;
}


GameModel::AddResult GameModel::addParticipant(const std::string& name, const Endpoint& endpoint, PlayerType type,
                                               PlayerStatus status, NodeRole role) {
    if (!hasFreeParticipantSlot()) return {JoinFailure::GameFull, 0};
    if (nextPlayerId_ >= std::numeric_limits<std::int32_t>::max()) return {JoinFailure::IdsExhausted, 0};
    std::int32_t id = nextPlayerId_;
    if (status == PlayerStatus::Playing) {
        if (!spawnSnakeFor(id)) return {JoinFailure::NoRoomForSnake, 0};
    }
    ++nextPlayerId_;
    Participant p;
    p.id = id;
    p.name = name;
    p.endpoint = endpoint;
    p.role = role;
    p.type = type;
    p.score = 0;
    p.status = status;
    participants_[id] = p;
    replenishFood();
    return {JoinFailure::None, id};
}

bool GameModel::removeParticipant(std::int32_t id) {
    if (!participants_.erase(id)) return false;
    snakes_.erase(id);
    replenishFood();
    return true;
}

StatusChangeResult GameModel::changeStatus(std::int32_t id, PlayerStatus status) {
    auto it = participants_.find(id);
    if (it == participants_.end()) return StatusChangeResult::UnknownPlayer;
    if (it->second.status == status) return StatusChangeResult::Unchanged;
    if (status == PlayerStatus::Viewing) {
        snakes_.erase(id);
        it->second.status = PlayerStatus::Viewing;
    } else {
        if (!spawnSnakeFor(id)) return StatusChangeResult::NoRoomForSnake;
        it->second.status = PlayerStatus::Playing;
    }
    replenishFood();
    return StatusChangeResult::Changed;
}

bool GameModel::steer(std::int32_t id, Direction d) {
    auto it = snakes_.find(id);
    if (it == snakes_.end()) return false;
    return it->second.turn(d, field_);
}

void GameModel::setRole(std::int32_t id, NodeRole role) {
    auto it = participants_.find(id);
    if (it != participants_.end()) it->second.role = role;
}

bool GameModel::advanceOrder() {
    if (stateOrder_ >= std::numeric_limits<std::int32_t>::max()) return false;
    ++stateOrder_;
    return true;
}

int GameModel::forceAddFood(int count) {
    std::vector<char> occupied(std::size_t(field_.cellCount()), 0);
    for (const auto& [id, sn] : snakes_)
        for (const Point& c : sn.cells()) occupied[std::size_t(field_.index(c))] = 1;
    for (const Point& f : foods_) occupied[std::size_t(field_.index(f))] = 1;
    std::vector<int> empty;
    for (int i = 0; i < field_.cellCount(); ++i)
        if (!occupied[std::size_t(i)]) empty.push_back(i);
    rng_->shuffle(empty);
    int added = 0;
    for (int i = 0; i < int(empty.size()) && added < count; ++i) {
        foods_.insert(field_.fromIndex(empty[std::size_t(i)]));
        ++added;
    }
    return added;
}

void GameModel::replenishFood() {
    int need = targetFood() - int(foods_.size());
    if (need <= 0) return;
    std::vector<char> occupied(std::size_t(field_.cellCount()), 0);
    for (const auto& [id, sn] : snakes_)
        for (const Point& c : sn.cells()) occupied[std::size_t(field_.index(c))] = 1;
    for (const Point& f : foods_) occupied[std::size_t(field_.index(f))] = 1;
    std::vector<int> empty;
    for (int i = 0; i < field_.cellCount(); ++i) if (!occupied[std::size_t(i)]) empty.push_back(i);
    rng_->shuffle(empty);
    for (int i = 0; i < need && i < int(empty.size()); ++i) foods_.insert(field_.fromIndex(empty[std::size_t(i)]));
}

std::vector<std::int32_t> GameModel::step() {
    struct Move { std::int32_t id; Point newHead; bool ate; };
    std::vector<Move> moves;

    std::set<Point> eaten;
    for (auto& [id, sn] : snakes_) {
        Point nh = sn.nextHead(field_);
        bool ate = foods_.count(nh) > 0;
        moves.push_back({id, nh, ate});
    }
    for (const Move& mv : moves) {
        Snake& sn = snakes_.at(mv.id);
        bool grow = mv.ate && int(sn.length()) < kMaxSnakeLength;
        sn.advance(mv.newHead, grow);
        if (mv.ate) { eaten.insert(mv.newHead); addScore(mv.id, 1); }
    }
    for (const Point& p : eaten) foods_.erase(p);

    struct Occupant { std::int32_t id; bool head; };
    std::map<Point, std::vector<Occupant>> occupancy;
    for (const auto& [id, sn] : snakes_) {
        bool first = true;
        for (const Point& c : sn.cells()) {
            occupancy[c].push_back({id, first});
            first = false;
        }
    }
    std::set<std::int32_t> dead;
    std::vector<std::pair<std::int32_t, int>> scoreDelta;
    for (const auto& [id, sn] : snakes_) {
        const auto& at = occupancy[sn.head()];
        std::set<std::int32_t> victims;
        bool dies = false;
        for (const Occupant& o : at) {
            if (o.id == id) { if (!o.head) dies = true; }   // своё тело — препятствие
            else { dies = true; victims.insert(o.id); }       // любая чужая клетка, включая голову
        }
        if (dies) dead.insert(id);
        for (std::int32_t v : victims) scoreDelta.emplace_back(v, 1);  // владелец «пострадавшей» змейки +1
    }
    for (const auto& [id, d] : scoreDelta) addScore(id, d);

    std::vector<std::int32_t> died(dead.begin(), dead.end());
    for (std::int32_t id : died) {
        snakes_.erase(id);
        auto it = participants_.find(id);
        if (it != participants_.end()) it->second.status = PlayerStatus::Viewing;
    }
    replenishFood();
    return died;
}

}