#pragma once
#include <functional>
#include <string>

#include "discovery/DiscoveryService.hpp"
#include "session/GameNode.hpp"
#include "ui/Screen.hpp"

namespace snakes::ui {

struct UiContext {
    GameNode& node;
    DiscoveryService& discovery;
    std::function<bool()> multicastAvailable;
    std::string playerName;
    bool quit = false;
    bool cheaterMode = false;   // toggle ~ in game
};

}  // namespace snakes::ui
