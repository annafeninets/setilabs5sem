#pragma once
#include <optional>
#include <string>

#include "model/GameModel.hpp"
#include "proto/Messages.hpp"

namespace snakes {

class StateMapper {
public:
    static proto::GameStateDto toDto(const ModelSnapshot& snap, std::int32_t senderId);

    static std::optional<ModelSnapshot> fromDto(const proto::GameStateDto& dto, const std::string& gameName,
                                                const GameConfig& config, const Endpoint& masterEndpoint,
                                                std::string* why = nullptr);

    static proto::GamePlayerDto playerToDto(const Participant& p, bool withEndpoint);
    static proto::GameAnnouncementDto announcement(const GameModel& model);

    static bool validAnnouncement(const proto::GameAnnouncementDto& a);

    static proto::SnakeDto snakeToDto(const Snake& s, const Field& field);
    static std::optional<Snake> snakeFromDto(const proto::SnakeDto& dto, const Field& field);
};

}