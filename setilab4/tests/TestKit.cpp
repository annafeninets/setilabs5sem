#include "TestKit.hpp"

namespace testkit {

int g_failures = 0;

void SimNet::send(const Endpoint& from, const Endpoint& to, const std::string& data) {
    ++sent;
    auto it = nodes.find(to);
    if (it == nodes.end() || !it->second->alive) return;
    if (randomPercent() < int(loss * 1000)) { ++dropped; return; }
    int copies = (randomPercent() < int(dup * 1000)) ? 2 : 1;
    for (int i = 0; i < copies; ++i) {
        int jitter = maxJitterMs ? rng.nextInt(maxJitterMs + 1) : 0;  // разные задержки дают перестановки
        queue.emplace(clock.now() + Millis(1 + jitter), Packet{clock.now(), from, to, data, false});
    }
}

void SimNet::multicast(const Endpoint& from, const std::string& data) {
    for (auto& [ep, n] : nodes)
        if (n->alive && ep != from) queue.emplace(clock.now() + Millis(1), Packet{clock.now(), from, ep, data, true});
}

void SimNet::deliverDue() {
    while (!queue.empty() && queue.begin()->first <= clock.now()) {
        Packet p = std::move(queue.begin()->second);
        queue.erase(queue.begin());
        auto it = nodes.find(p.to);
        if (it != nodes.end() && it->second->alive) it->second->node->onDatagram(p.from, p.data, p.mcast);
    }
}

SimNode::SimNode(SimNet& n, int index, unsigned seed) : net(n), ep(Endpoint::make(10, 0, 0, index, 5000)), rng(seed) {
    messenger = std::make_unique<ReliableMessenger>(*this, net.clock, params);
    catalog = std::make_unique<GameCatalog>(net.clock);
    discovery = std::make_unique<DiscoveryService>(*messenger, *catalog, net.clock, [] { return std::optional<Endpoint>(); });
    node = std::make_unique<GameNode>(*messenger, *this, net.clock, rng, *catalog, *discovery, [] { return std::optional<Endpoint>(); });
    net.nodes[ep] = this;
}

void run(SimNet& net, std::vector<SimNode*> nodes, int ms) {
    for (int t = 0; t < ms; t += 10) {
        net.clock.advance(Millis(10));
        net.deliverDue();
        for (auto* n : nodes) n->tick();
        net.deliverDue();
    }
}

std::optional<SessionView> viewOf(SimNode& n) { return n.node->view(); }

}  // namespace testkit
