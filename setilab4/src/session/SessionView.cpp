#include "session/SessionView.hpp"

#include <algorithm>

namespace snakes {

    SessionView buildView(const GameModel& model, std::int32_t selfId) {
        SessionView v;
        v.gameName = model.name();
        v.config = model.config();
        v.selfId = selfId;
        v.nextPlayerId = model.nextPlayerId();
        for (const auto& [id, p] : model.participants()) {
            PlayerRow row;
            row.id = id;
            row.name = p.name;
            row.score = p.score;
            row.role = p.role;
            row.status = p.status;
            row.isSelf = id == selfId;
            row.endpoint = p.endpoint;
            row.type = p.type;
            if (row.isSelf) {
                v.selfRole = p.role;
                v.selfStatus = p.status;
            }
            v.players.push_back(std::move(row));
        }
        std::sort(v.players.begin(), v.players.end(), [](const PlayerRow& a, const PlayerRow& b) {
            if (a.score != b.score) return a.score > b.score;
            return a.id < b.id;
        });
        for (const auto& [id, s] : model.snakes()) {
            SnakeView sv;
            sv.ownerId = id;
            sv.cells.assign(s.cells().begin(), s.cells().end());
            v.snakes.push_back(std::move(sv));
        }
        v.foods.assign(model.foods().begin(), model.foods().end());
        v.snakeCount = int(model.snakes().size());
        v.targetFood = model.targetFood();
        v.foodOnField = int(model.foods().size());
        v.stateOrder = model.stateOrder();
        v.canReturnToGame = v.snakeCount < kMaxSnakes;
        return v;
    }

}