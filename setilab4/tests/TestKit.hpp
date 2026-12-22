#pragma once
// Мини-фреймворк тестов и симулятор сети (потери, дубли, перестановки) на ручных часах.
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/Clock.hpp"
#include "core/Random.hpp"
#include "discovery/DiscoveryService.hpp"
#include "session/GameNode.hpp"

namespace testkit {

struct Registry {
    std::vector<std::pair<std::string, std::function<void()>>> tests;
    static Registry& get() { static Registry r; return r; }
};
struct Reg { Reg(const char* n, std::function<void()> f) { Registry::get().tests.emplace_back(n, std::move(f)); } };
extern int g_failures;

#define TEST(name) static void name(); static testkit::Reg reg_##name(#name, name); static void name()
#define CHECK(cond) do { if (!(cond)) { std::cerr << "  CHECK FAILED " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; ++testkit::g_failures; } } while (0)

using namespace snakes;

class SimNode;

class SimNet {
public:
    SimNet(ManualClock& clock, unsigned seed) : clock(clock), rng(seed) {}
    double loss = 0, dup = 0;
    int maxJitterMs = 0;
    ManualClock& clock;
    std::map<Endpoint, SimNode*> nodes;
    void send(const Endpoint& from, const Endpoint& to, const std::string& data);
    void multicast(const Endpoint& from, const std::string& data);
    void deliverDue();
    int randomPercent() { return rng.nextInt(1000); }
    MtRandom rng;
    struct Packet { TimePoint at; Endpoint from, to; std::string data; bool mcast; };
    std::multimap<TimePoint, Packet> queue;
    int sent = 0, dropped = 0;
};

class SimNode final : public ITransport {
public:
    SimNode(SimNet& net, int index, unsigned seed);
    ~SimNode() override { net.nodes.erase(ep); }
    void sendTo(const Endpoint& to, const std::string& d) override { if (alive) net.send(ep, to, d); }
    void sendMulticast(const std::string& d) override { if (alive) net.multicast(ep, d); }
    bool isSelf(const Endpoint& e) const override { return e == ep; }
    void tick() { if (alive) node->tick(); }

    SimNet& net;
    Endpoint ep;
    bool alive = true;
    MtRandom rng;
    MessengerParams params;
    std::unique_ptr<ReliableMessenger> messenger;
    std::unique_ptr<GameCatalog> catalog;
    std::unique_ptr<DiscoveryService> discovery;
    std::unique_ptr<GameNode> node;
};

// Прокрутить виртуальное время на ms миллисекунд шагами по 10 мс.
void run(SimNet& net, std::vector<SimNode*> nodes, int ms);
std::optional<SessionView> viewOf(SimNode& n);

}  // namespace testkit
