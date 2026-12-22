#pragma once
#include <string>

#include "core/Endpoint.hpp"
#include "core/Types.hpp"

namespace snakes {

// Участник игры: сетевая роль и статус игры независимы.
struct Participant {
    std::int32_t id = 0;
    std::string name;
    Endpoint endpoint;  // для самого MASTER не используется (в протоколе берётся из UDP-пакета)
    NodeRole role = NodeRole::Normal;
    PlayerType type = PlayerType::Human;
    std::int32_t score = 0;
    PlayerStatus status = PlayerStatus::Viewing;
};

}  // namespace snakes
