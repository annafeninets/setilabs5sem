#pragma once
#include <string>

#include "core/Endpoint.hpp"
#include "core/Types.hpp"

namespace snakes {

struct Participant {
    std::int32_t id = 0;
    std::string name;
    Endpoint endpoint;
    NodeRole role = NodeRole::Normal;
    PlayerType type = PlayerType::Human;
    std::int32_t score = 0;
    PlayerStatus status = PlayerStatus::Viewing;
};

}