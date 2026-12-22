#pragma once
// Преобразование между внутренней моделью и DTO протокола (адаптер между слоями).
#include <optional>
#include <string>

#include "model/GameModel.hpp"
#include "proto/Messages.hpp"

namespace snakes {

class StateMapper {
public:
    // Снимок -> GameState. Endpoint участника senderId (отправитель сообщения) не записывается.
    static proto::GameStateDto toDto(const ModelSnapshot& snap, std::int32_t senderId);

    // Проверяет смысл всех полей и собирает снимок. masterEndpoint — адрес из UDP-пакета отправителя State.
    // При ошибке возвращает nullopt и описывает причину в *why.
    static std::optional<ModelSnapshot> fromDto(const proto::GameStateDto& dto, const std::string& gameName,
                                                const GameConfig& config, const Endpoint& masterEndpoint,
                                                std::string* why = nullptr);

    // Игрок для Announcement (без адресов).
    static proto::GamePlayerDto playerToDto(const Participant& p, bool withEndpoint);
    static proto::GameAnnouncementDto announcement(const GameModel& model);

    // Проверка описания игры из Announcement, полученного из сети.
    static bool validAnnouncement(const proto::GameAnnouncementDto& a);

    // Кодирование и восстановление тела змейки (путь тела, а не кратчайший путь по тору).
    static proto::SnakeDto snakeToDto(const Snake& s, const Field& field);
    static std::optional<Snake> snakeFromDto(const proto::SnakeDto& dto, const Field& field);
};

}  // namespace snakes
