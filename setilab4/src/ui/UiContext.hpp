#pragma once
#include <functional>
#include <string>

#include "discovery/DiscoveryService.hpp"
#include "session/GameNode.hpp"
#include "ui/Screen.hpp"

namespace snakes::ui {

// Всё, что экранам нужно от приложения.
struct UiContext {
    GameNode& node;
    DiscoveryService& discovery;
    std::function<bool()> multicastAvailable;
    std::string playerName;  // последнее введённое имя
    bool quit = false;
};

}  // namespace snakes::ui
