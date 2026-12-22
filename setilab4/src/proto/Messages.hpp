#pragma once
// Объекты передачи данных (DTO), повторяющие схему snakes.proto (protocol v2).
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/GameConfig.hpp"
#include "core/Types.hpp"

namespace snakes::proto {

struct Coord {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct GamePlayerDto {
    std::string name;
    std::int32_t id = 0;
    std::optional<std::string> ipAddress;
    std::optional<std::int32_t> port;
    NodeRole role = NodeRole::Normal;
    PlayerType type = PlayerType::Human;
    std::int32_t score = 0;
    PlayerStatus status = PlayerStatus::Viewing;
};

struct SnakeDto {
    std::int32_t playerId = 0;
    std::vector<Coord> points;  // голова (абсолютно), затем осевые смещения
    Direction headDirection = Direction::Right;
};

struct GameStateDto {
    std::int32_t stateOrder = 0;
    std::vector<SnakeDto> snakes;
    std::vector<Coord> foods;
    std::vector<GamePlayerDto> players;
    std::int32_t nextPlayerId = 1;
};

struct GameAnnouncementDto {
    std::vector<GamePlayerDto> players;
    GameConfig config;
    bool canJoin = true;
    std::string gameName;
};

struct PingMsg {};
struct SteerMsg { Direction direction = Direction::Up; };
struct AckMsg {};
struct StateMsg { GameStateDto state; };
struct AnnouncementMsg { std::vector<GameAnnouncementDto> games; };
struct JoinMsg {
    PlayerType playerType = PlayerType::Human;
    std::string playerName;
    std::string gameName;
    PlayerStatus requestedStatus = PlayerStatus::Playing;
};
struct ErrorMsg {
    std::string message;
    std::int64_t requestSeq = 0;
};
struct NodeRoleChangeMsg {
    std::optional<NodeRole> senderRole;
    std::optional<NodeRole> receiverRole;
    std::int32_t stateOrder = 0;
};
struct DiscoverMsg {};
struct PlayerStatusChangeMsg { PlayerStatus status = PlayerStatus::Playing; };
struct LeaveMsg {};

using MessageBody = std::variant<PingMsg, SteerMsg, AckMsg, StateMsg, AnnouncementMsg, JoinMsg, ErrorMsg,
                                 NodeRoleChangeMsg, DiscoverMsg, PlayerStatusChangeMsg, LeaveMsg>;

// Оболочка любого UDP-сообщения (protocol_version всегда 2 и в DTO не хранится).
struct GameMessage {
    std::int64_t msgSeq = 0;
    std::optional<std::int32_t> senderId;
    std::optional<std::int32_t> receiverId;
    std::optional<std::string> gameName;
    MessageBody body;

    template <class T> bool is() const { return std::holds_alternative<T>(body); }
    template <class T> const T& as() const { return std::get<T>(body); }
};

// Сообщения, которые обязаны подтверждаться ACK-ом (всё, кроме Announcement, Discover и Ack).
inline bool requiresAck(const MessageBody& b) {
    return !std::holds_alternative<AnnouncementMsg>(b) && !std::holds_alternative<DiscoverMsg>(b) &&
           !std::holds_alternative<AckMsg>(b);
}

}  // namespace snakes::proto
