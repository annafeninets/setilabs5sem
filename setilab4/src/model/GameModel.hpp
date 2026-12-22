#pragma once
// Авторитетная модель игры: правила поля, змеек, еды, очков и участников. Не знает о сети.
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/GameConfig.hpp"
#include "core/Random.hpp"
#include "model/Field.hpp"
#include "model/Participant.hpp"
#include "model/Snake.hpp"

namespace snakes {

// Плоский снимок состояния (для передачи по сети и восстановления у заместителя).
struct ModelSnapshot {
    std::string gameName;
    GameConfig config;
    std::int32_t stateOrder = 0;
    std::int32_t nextPlayerId = 1;
    std::vector<Participant> participants;
    std::vector<Snake> snakes;
    std::vector<Point> foods;
};

enum class JoinFailure { None, GameFull, NoRoomForSnake, IdsExhausted };
enum class StatusChangeResult { Changed, Unchanged, NoRoomForSnake, UnknownPlayer };

class GameModel {
public:
    GameModel(std::string gameName, GameConfig config, IRandom& rng);
    static GameModel fromSnapshot(const ModelSnapshot& s, IRandom& rng);
    ModelSnapshot snapshot() const;

    // --- чтение ---
    const std::string& name() const { return name_; }
    const GameConfig& config() const { return config_; }
    const Field& field() const { return field_; }
    const std::map<std::int32_t, Participant>& participants() const { return participants_; }
    const std::map<std::int32_t, Snake>& snakes() const { return snakes_; }
    const std::set<Point>& foods() const { return foods_; }
    std::int32_t stateOrder() const { return stateOrder_; }
    std::int32_t nextPlayerId() const { return nextPlayerId_; }
    const Participant* find(std::int32_t id) const;
    const Participant* findByRole(NodeRole role) const;
    const Participant* findByEndpoint(const Endpoint& ep) const;
    const Snake* snakeOf(std::int32_t id) const;
    int targetFood() const { return config_.foodStatic + int(snakes_.size()); }
    // Есть ли место для ещё одной змейки (квадрат 5x5 без чужих змеек и еды в стартовых клетках).
    bool canSpawnSnake() const;
    // Можно ли сейчас принять нового игрока (PLAYING): есть место и лимиты не исчерпаны.
    bool canAcceptPlayer() const;
    bool hasFreeParticipantSlot() const { return int(participants_.size()) < kMaxParticipants; }

    // --- команды (выполняет только MASTER) ---
    struct AddResult { JoinFailure failure = JoinFailure::None; std::int32_t id = 0; };
    AddResult addParticipant(const std::string& name, const Endpoint& endpoint, PlayerType type,
                             PlayerStatus status, NodeRole role);
    bool removeParticipant(std::int32_t id);
    StatusChangeResult changeStatus(std::int32_t id, PlayerStatus status);
    bool steer(std::int32_t id, Direction d);
    void setRole(std::int32_t id, NodeRole role);
    // Один ход всех змеек. Возвращает идентификаторы погибших игроков.
    std::vector<std::int32_t> step();
    void replenishFood();
    // Следующий номер состояния; false, если диапазон исчерпан (игра должна завершиться).
    bool advanceOrder();
    void setStateOrder(std::int32_t v) { stateOrder_ = v; }

private:
    bool spawnSnakeFor(std::int32_t id);
    void addScore(std::int32_t id, int delta);

    std::string name_;
    GameConfig config_;
    Field field_;
    IRandom* rng_;
    std::map<std::int32_t, Participant> participants_;
    std::map<std::int32_t, Snake> snakes_;
    std::set<Point> foods_;
    std::int32_t stateOrder_ = 0;
    std::int32_t nextPlayerId_ = 1;
};

}  // namespace snakes
