#pragma once
#include <functional>
#include <optional>

#include "core/Clock.hpp"
#include "core/Random.hpp"
#include "discovery/GameCatalog.hpp"
#include "net/ITransport.hpp"
#include "net/ReliableMessenger.hpp"

namespace snakes {

// Общие сервисы, которые узел передаёт контроллерам сессии (внедрение зависимостей).
struct SessionServices {
    ReliableMessenger& messenger;
    ITransport& transport;
    const IClock& clock;
    IRandom& rng;
    GameCatalog& catalog;
    std::function<std::optional<Endpoint>()> courseServer;
};

}  // namespace snakes
