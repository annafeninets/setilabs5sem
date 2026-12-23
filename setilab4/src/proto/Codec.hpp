#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "proto/Messages.hpp"

namespace snakes::proto {

class Codec {
public:
    static std::string encode(const GameMessage& m);
    static std::optional<GameMessage> decode(std::string_view datagram);
};

}