#pragma once
// Модель представления для интерфейса: всё, что нужно показать на экране игры.
#include <string>
#include <vector>

#include "core/GameConfig.hpp"
#include "core/Types.hpp"
#include "model/GameModel.hpp"

namespace snakes {

struct PlayerRow {
    std::int32_t id = 0;
    std::string name;
    std::int32_t score = 0;
    NodeRole role = NodeRole::Normal;      // сетевая роль
    PlayerStatus status = PlayerStatus::Viewing;  // участие в игре — отдельно от роли
    bool isSelf = false;
};

struct SnakeView {
    std::int32_t ownerId = 0;
    std::vector<Point> cells;  // голова первой
};

struct SessionView {
    std::string gameName;
    GameConfig config;
    std::int32_t selfId = 0;
    NodeRole selfRole = NodeRole::Normal;
    PlayerStatus selfStatus = PlayerStatus::Viewing;
    std::vector<PlayerRow> players;
    std::vector<SnakeView> snakes;
    std::vector<Point> foods;
    int snakeCount = 0;
    int targetFood = 0;
    int foodOnField = 0;
    std::int32_t stateOrder = 0;
    bool statusRequestPending = false;  // запрос смены статуса отправлен, снимка ещё нет
    bool leaving = false;
    bool inviteRobotActive = false;     // только MASTER
    bool canInviteRobot = false;
    bool canReturnToGame = true;        // есть ли шанс вернуться (по числу змеек)
};

SessionView buildView(const GameModel& model, std::int32_t selfId);

}  // namespace snakes
