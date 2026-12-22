// Змейка по сети (protocol v2). Точка сборки: создаёт сервисы и передаёт их интерфейсу.
#include <cstdlib>
#include <cstring>
#include <iostream>

#include "core/Clock.hpp"
#include "core/Random.hpp"
#include "discovery/DiscoveryService.hpp"
#include "net/HostResolver.hpp"
#include "net/UdpTransport.hpp"
#include "session/GameNode.hpp"
#include "ui/Curses.hpp"
#include "ui/TuiApp.hpp"

int main(int argc, char** argv) {
    using namespace snakes;
    // Адрес сервера курса задаётся в конфигурации; пользователь вводить его не должен.
    std::string host = "snakes.ippolitov.me";
    std::uint16_t port = 9193;
    std::string name;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a.rfind("--server=", 0) == 0) {  // для отладки: --server=host:port
            auto v = a.substr(9);
            auto colon = v.rfind(':');
            if (colon != std::string::npos) { host = v.substr(0, colon); port = std::uint16_t(std::atoi(v.c_str() + colon + 1)); }
        } else if (a.rfind("--name=", 0) == 0) {
            name = a.substr(7);
        } else {
            std::cerr << "Использование: snakes [--name=ИМЯ] [--server=host:port]\n";
            return 2;
        }
    }
    try {
        SteadyClock clock;
        MtRandom rng;
        UdpTransport transport;
        HostResolver resolver(host, port);  // единственный фоновый поток приложения
        auto server = [&resolver] { return resolver.current(); };
        ReliableMessenger messenger(transport, clock);
        GameCatalog catalog(clock);
        DiscoveryService discovery(messenger, catalog, clock, server);
        GameNode node(messenger, transport, clock, rng, catalog, discovery, server);
        ui::CursesSession curses;
        ui::TuiApp app(transport, node, discovery, name);
        return app.run();
    } catch (const std::exception& e) {
        std::cerr << "Ошибка: " << e.what() << "\n";
        return 1;
    }
}
