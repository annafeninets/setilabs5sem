#pragma once
#include <memory>

#include "net/UdpTransport.hpp"
#include "ui/GameScreen.hpp"
#include "ui/LobbyScreen.hpp"

namespace snakes::ui {

class TuiApp {
public:
    TuiApp(UdpTransport& transport, GameNode& node, DiscoveryService& discovery, std::string defaultName);
    int run();

private:
    Screen& currentScreen();
    void pumpNetwork();
    bool readKey(Key& k);

    UdpTransport& transport_;
    UiContext ctx_;
    LobbyScreen lobby_;
    GameScreen game_;
    ConnectingScreen connecting_;
};

}