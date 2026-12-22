#include "ui/TuiApp.hpp"

#include <poll.h>

#include "ui/Curses.hpp"

namespace snakes::ui {

TuiApp::TuiApp(UdpTransport& transport, GameNode& node, DiscoveryService& discovery, std::string defaultName)
    : transport_(transport),
      ctx_{node, discovery, [&transport] { return transport.multicastAvailable(); }, std::move(defaultName), false},
      lobby_(ctx_), game_(ctx_), connecting_(ctx_) {}

Screen& TuiApp::currentScreen() {
    if (!ctx_.node.inSession()) return lobby_;
    if (ctx_.node.connecting()) return connecting_;
    return game_;
}

void TuiApp::pumpNetwork() {
    std::vector<UdpTransport::Received> in;
    transport_.receiveAll(false, in);
    transport_.receiveAll(true, in);
    for (auto& r : in) ctx_.node.onDatagram(r.from, r.data, r.viaMulticast);
}

bool TuiApp::readKey(Key& k) {
    wint_t ch;
    int r = get_wch(&ch);
    if (r == ERR) return false;
    k.isChar = (r == OK);
    k.code = ch;
    return true;
}

int TuiApp::run() {
    using clk = std::chrono::steady_clock;
    auto lastDraw = clk::now() - std::chrono::seconds(1);
    auto lastIfaces = clk::now();
    bool leavingOnQuit = false;
    auto quitDeadline = clk::now();
    for (;;) {
        pollfd fds[3] = {{transport_.gameFd(), POLLIN, 0}, {transport_.multicastFd(), POLLIN, 0}, {0, POLLIN, 0}};
        poll(fds, 3, 20);  // не больше 20 мс: тики, повторы и перерисовка идут независимо от трафика
        pumpNetwork();
        auto now = clk::now();
        if (now - lastIfaces > std::chrono::seconds(5)) { transport_.refreshInterfaces(); lastIfaces = now; }
        ctx_.node.tick();

        bool dirty = false;
        Key k;
        while (readKey(k)) {
            dirty = true;
            if (!k.isChar && k.code == KEY_RESIZE) { clear(); continue; }
            currentScreen().handleKey(k);
        }
        if (ctx_.quit && !leavingOnQuit) {
            if (ctx_.node.inSession()) {  // при выходе из программы сначала корректно покидаем игру
                ctx_.node.leave();
                leavingOnQuit = true;
                quitDeadline = now + std::chrono::milliseconds(1500);
            } else {
                return 0;
            }
        }
        if (leavingOnQuit && (!ctx_.node.inSession() || now > quitDeadline)) return 0;

        if (dirty || now - lastDraw > std::chrono::milliseconds(50)) {
            lastDraw = now;
            erase();
            currentScreen().draw();
            refresh();
        }
    }
}

}  // namespace snakes::ui
