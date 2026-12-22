#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "proto/Messages.hpp"

namespace snakes::proto {

// Сериализация/разбор GameMessage. Разбор возвращает nullopt для любой некорректной датаграммы:
// битый формат, не 2 версия протокола, нет обязательных полей, неверные enum, невалидный UTF-8,
// размер больше 1200 байт. Неизвестные поля пропускаются и в исходящие сообщения не попадают.
class Codec {
public:
    static std::string encode(const GameMessage& m);
    static std::optional<GameMessage> decode(std::string_view datagram);
};

}  // namespace snakes::proto
