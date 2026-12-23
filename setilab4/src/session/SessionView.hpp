#pragma once
#include <string>
#include <vector>

#include "core/Endpoint.hpp"
#include "core/GameConfig.hpp"
#include "core/Types.hpp"
#include "model/GameModel.hpp"

namespace snakes {

    struct PlayerRow {
        std::int32_t id = 0;
        std::string name;
        std::int32_t score = 0;
        NodeRole role = NodeRole::Normal;
        PlayerStatus status = PlayerStatus::Viewing;
        bool isSelf = false;
        Endpoint endpoint;           // для cheater-mod
        PlayerType type = PlayerType::Human;
    };

    struct SnakeView {
        std::int32_t ownerId = 0;
        std::vector<Point> cells;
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
        std::int32_t nextPlayerId = 0;   // для cheater-mod
        bool statusRequestPending = false;
        bool leaving = false;
        bool inviteRobotActive = false;
        bool canInviteRobot = false;
        bool canReturnToGame = true;
        int pathMtu = 1500;
        std::size_t maxPacketBytes = 1200;
    };

    SessionView buildView(const GameModel& model, std::int32_t selfId);

}