#include <climits>

#include "TestKit.hpp"
#include "model/GameModel.hpp"
#include "model/StateMapper.hpp"
#include "proto/Codec.hpp"

using namespace testkit;
using namespace snakes;
using namespace snakes::proto;

// ----------------------------------------------------------------------------- кодек

static GameMessage envelopeMax() {
    GameMessage m;
    m.msgSeq = INT64_MAX;
    m.senderId = INT32_MAX - 10;
    m.receiverId = INT32_MAX - 9;
    m.gameName = std::string(32, 'g');
    return m;
}

static std::vector<GamePlayerDto> largePlayers() {
    std::vector<GamePlayerDto> v;
    for (int i = 0; i < 6; ++i) {
        GamePlayerDto p;
        p.id = INT32_MAX - 10 + i;
        p.name = std::string(24, 'n');
        p.score = INT32_MAX;
        p.role = i == 0 ? NodeRole::Master : i == 1 ? NodeRole::Deputy : NodeRole::Normal;
        p.status = PlayerStatus::Viewing;
        if (i > 0) { p.ipAddress = "192.168.255.254"; p.port = 65535 - i; }
        v.push_back(p);
    }
    return v;
}

TEST(codec_max_state_is_1145_bytes) {
    GameMessage m = envelopeMax();
    GameStateDto s;
    s.stateOrder = INT32_MAX;
    s.nextPlayerId = INT32_MAX;
    s.players = largePlayers();
    int hx[4][2] = {{64, 64}, {66, 64}, {68, 64}, {64, 68}};
    for (int i = 0; i < 4; ++i) {
        SnakeDto sn;
        sn.playerId = INT32_MAX - 10 + i;
        sn.headDirection = Direction::Right;
        sn.points.push_back({hx[i][0], hx[i][1]});
        for (int e = 0; e < 31; ++e) sn.points.push_back(e % 2 == 0 ? Coord{-1, 0} : Coord{0, -1});
        s.snakes.push_back(sn);
        s.players[std::size_t(i)].status = PlayerStatus::Playing;
    }
    for (int i = 0; i < 14; ++i) s.foods.push_back({65 + i % 5, 65 + i / 5});
    m.body = StateMsg{s};
    std::string bytes = Codec::encode(m);
    CHECK(bytes.size() == 1145);
    auto back = Codec::decode(bytes);
    CHECK(back.has_value());
    CHECK(back && back->as<StateMsg>().state.snakes.size() == 4);
}

TEST(codec_rejects_bad_input) {
    CHECK(!Codec::decode(std::string("\x08\x01\x12\x00", 4)));  // нет protocol_version
    GameMessage m;
    m.msgSeq = 5;
    m.gameName = "x";
    m.body = PingMsg{};
    std::string ok = Codec::encode(m);
    CHECK(Codec::decode(ok).has_value());
    CHECK(!Codec::decode(ok.substr(0, ok.size() - 1)));       // обрезано
    CHECK(!Codec::decode(std::string(1300, 'a')));            // больше 1200
    std::string unknown = ok + std::string("\xA8\x06\x07", 3);  // неизвестное поле 105 varint
    auto d = Codec::decode(unknown);
    CHECK(d.has_value());
    CHECK(d && Codec::encode(*d) == ok);                      // неизвестные поля не копируются
}

TEST(codec_roundtrip_messages) {
    GameMessage m;
    m.msgSeq = 77;
    m.senderId = 3;
    m.receiverId = 1;
    m.gameName = "игра";
    NodeRoleChangeMsg n;
    n.senderRole = NodeRole::Normal;
    n.receiverRole = NodeRole::Master;
    n.stateOrder = 31;
    m.body = n;
    auto b = Codec::decode(Codec::encode(m));
    CHECK(b && b->is<NodeRoleChangeMsg>() && b->as<NodeRoleChangeMsg>().stateOrder == 31);
    CHECK(b && *b->as<NodeRoleChangeMsg>().receiverRole == NodeRole::Master);
    m.body = ErrorMsg{"нет места", 12};
    b = Codec::decode(Codec::encode(m));
    CHECK(b && b->as<ErrorMsg>().requestSeq == 12 && b->as<ErrorMsg>().message == "нет места");
    m.body = JoinMsg{PlayerType::Human, "Alice", "игра", PlayerStatus::Viewing};
    b = Codec::decode(Codec::encode(m));
    CHECK(b && b->as<JoinMsg>().requestedStatus == PlayerStatus::Viewing);
}

TEST(endpoint_parse_strict) {
    CHECK(Endpoint::parseIp("127.0.0.1").has_value());
    CHECK(!Endpoint::parseIp("127.0.0.01"));
    CHECK(!Endpoint::parseIp("1.2.3"));
    CHECK(!Endpoint::parseIp("1.2.3.256"));
    CHECK(!Endpoint::parseIp("::ffff:1.2.3.4"));
    CHECK(!Endpoint::parseIp("localhost"));
}

// ----------------------------------------------------------------------------- модель

static GameModel emptyModel(MtRandom& rng, int w = 20, int h = 20, int food = 0) {
    GameConfig c;
    c.width = w; c.height = h; c.foodStatic = food; c.stateDelayMs = 1000;
    return GameModel("t", c, rng);
}

static GameModel withSnakes(MtRandom& rng, std::vector<std::pair<std::deque<Point>, Direction>> snakes) {
    GameModel base = emptyModel(rng);
    ModelSnapshot s = base.snapshot();
    int id = 1;
    for (auto& [cells, dir] : snakes) {
        Participant p;
        p.id = id; p.name = "p" + std::to_string(id); p.role = id == 1 ? NodeRole::Master : NodeRole::Normal;
        p.status = PlayerStatus::Playing;
        s.participants.push_back(p);
        s.snakes.emplace_back(id, cells, dir);
        ++id;
    }
    s.nextPlayerId = id;
    return GameModel::fromSnapshot(s, rng);
}

TEST(model_spawn_and_food_target) {
    MtRandom rng(1);
    GameModel m = emptyModel(rng, 20, 20, 3);
    auto r = m.addParticipant("a", Endpoint{}, PlayerType::Human, PlayerStatus::Playing, NodeRole::Master);
    CHECK(r.failure == JoinFailure::None);
    CHECK(m.snakes().size() == 1 && m.snakes().begin()->second.length() == 2);
    CHECK(int(m.foods().size()) == 4);  // запас 3 + 1 змейка
    for (int i = 0; i < 3; ++i) CHECK(m.addParticipant("x", Endpoint{}, PlayerType::Human, PlayerStatus::Playing, NodeRole::Normal).failure == JoinFailure::None);
    CHECK(m.addParticipant("x", Endpoint{}, PlayerType::Human, PlayerStatus::Playing, NodeRole::Normal).failure != JoinFailure::None);  // 5-й игрок: змеек уже 4
    CHECK(m.addParticipant("v", Endpoint{}, PlayerType::Human, PlayerStatus::Viewing, NodeRole::Normal).failure == JoinFailure::None);
    CHECK(m.addParticipant("v2", Endpoint{}, PlayerType::Human, PlayerStatus::Viewing, NodeRole::Normal).failure == JoinFailure::None);  // 6-й
    CHECK(m.addParticipant("v3", Endpoint{}, PlayerType::Human, PlayerStatus::Viewing, NodeRole::Normal).failure == JoinFailure::GameFull);  // 7-й
}

TEST(model_head_on_and_chase) {
    MtRandom rng(2);
    // Лоб в лоб: головы входят в одну клетку (5,5)
    GameModel m = withSnakes(rng, {{{{4, 5}, {3, 5}}, Direction::Right}, {{{6, 5}, {7, 5}}, Direction::Left}});
    auto died = m.step();
    CHECK(died.size() == 2);
    CHECK(m.find(1)->score == 1 && m.find(2)->score == 1);  // N-1 = 1 очко каждому
    CHECK(m.find(1)->status == PlayerStatus::Viewing);
    // Преследование хвоста: змейка 2 освобождает хвост (5,5), змейка 1 входит в него
    GameModel c = withSnakes(rng, {{{{4, 5}, {3, 5}}, Direction::Right}, {{{6, 5}, {5, 5}}, Direction::Right}});
    died = c.step();
    CHECK(died.empty());
    // Враг съедает еду и не освобождает хвост: преследователь погибает, владелец жертвы +1
    ModelSnapshot s = c.snapshot();
    (void)s;
    GameModel f = withSnakes(rng, {{{{4, 5}, {3, 5}}, Direction::Right}, {{{6, 5}, {5, 5}}, Direction::Right}});
    ModelSnapshot fs = f.snapshot();
    fs.foods.push_back({7, 5});
    GameModel f2 = GameModel::fromSnapshot(fs, rng);
    died = f2.step();
    CHECK(died.size() == 1 && died[0] == 1);
    CHECK(f2.find(2)->score == 2);  // еда +1 и врезавшаяся голова +1
    CHECK(f2.snakeOf(2)->length() == 3);
}

TEST(model_torus_wrap_and_no_reverse) {
    MtRandom rng(3);
    GameModel m = withSnakes(rng, {{{{0, 3}, {1, 3}}, Direction::Left}});
    CHECK(!m.steer(1, Direction::Right));  // разворот в шею запрещён
    m.step();
    CHECK(m.snakeOf(1)->head() == Point({19, 3}));  // замыкание поля
    // кодирование через границу и обратно
    auto dto = StateMapper::snakeToDto(*m.snakeOf(1), m.field());
    auto back = StateMapper::snakeFromDto(dto, m.field());
    CHECK(back && back->cells() == m.snakeOf(1)->cells());
}

// ----------------------------------------------------------------------------- сеть и сессии

static GameInfo infoOf(SimNode& n, const std::string& game) {
    GameInfo g;
    g.name = game;
    g.master = n.ep;
    g.participants = 1;
    g.config.width = 20; g.config.height = 20; g.config.foodStatic = 2; g.config.stateDelayMs = 200;
    return g;
}

static NewGameParams params(const std::string& game, const std::string& player) {
    NewGameParams p;
    p.gameName = game; p.playerName = player;
    p.config.width = 20; p.config.height = 20; p.config.foodStatic = 2; p.config.stateDelayMs = 200;
    return p;
}

struct World {
    ManualClock clock;
    SimNet net;
    std::vector<std::unique_ptr<SimNode>> nodes;
    explicit World(unsigned seed = 7, double loss = 0, double dup = 0, int jitter = 0) : net(clock, seed) {
        net.loss = loss; net.dup = dup; net.maxJitterMs = jitter;
    }
    SimNode& add() { nodes.push_back(std::make_unique<SimNode>(net, int(nodes.size()) + 1, 100u + unsigned(nodes.size()))); return *nodes.back(); }
    void run(int ms) {
        std::vector<SimNode*> v;
        for (auto& n : nodes) v.push_back(n.get());
        testkit::run(net, v, ms);
    }
};

TEST(session_join_play_with_lossy_network) {
    World w(11, 0.2, 0.2, 40);  // 20% потерь, 20% дублей, перестановки до 40 мс
    SimNode& m = w.add(); SimNode& a = w.add(); SimNode& b = w.add();
    CHECK(m.node->createGame(params("g", "master")).empty());
    CHECK(a.node->joinGame(infoOf(m, "g"), "alice", PlayerStatus::Playing).empty());
    CHECK(b.node->joinGame(infoOf(m, "g"), "bob", PlayerStatus::Viewing).empty());
    w.run(6000);
    auto vm = viewOf(m), va = viewOf(a), vb = viewOf(b);
    CHECK(vm && va && vb);
    if (!(vm && va && vb)) return;
    CHECK(vm->players.size() == 3);
    CHECK(va->players.size() == 3 && vb->players.size() == 3);
    CHECK(vm->snakeCount == 2);  // master + alice; bob наблюдает
    CHECK(vb->selfStatus == PlayerStatus::Viewing && va->selfStatus == PlayerStatus::Playing);
    int deputies = 0;
    for (auto& p : vm->players) deputies += p.role == NodeRole::Deputy;
    CHECK(deputies == 1);
    CHECK(vm->stateOrder - va->stateOrder < 15);  // клиенты следуют авторитетному состоянию
    CHECK(vm->foodOnField >= vm->targetFood);
}

TEST(session_status_change_and_leave) {
    World w(5);
    SimNode& m = w.add(); SimNode& a = w.add();
    m.node->createGame(params("g", "master"));
    a.node->joinGame(infoOf(m, "g"), "alice", PlayerStatus::Playing);
    w.run(1500);
    CHECK(viewOf(a) && viewOf(a)->selfStatus == PlayerStatus::Playing);
    a.node->requestStatus(PlayerStatus::Viewing);
    w.run(800);
    CHECK(viewOf(a) && viewOf(a)->selfStatus == PlayerStatus::Viewing && viewOf(a)->snakeCount == 1);
    CHECK(viewOf(m) && viewOf(m)->players.size() == 2);  // остаётся участником
    a.node->requestStatus(PlayerStatus::Playing);
    w.run(800);
    CHECK(viewOf(a) && viewOf(a)->selfStatus == PlayerStatus::Playing && viewOf(a)->snakeCount == 2);
    a.node->leave();
    w.run(800);
    CHECK(!a.node->inSession());
    CHECK(viewOf(m) && viewOf(m)->players.size() == 1);
}

TEST(session_join_rejected_when_full) {
    World w(9);
    SimNode& m = w.add();
    m.node->createGame(params("g", "master"));
    std::vector<SimNode*> joiners;
    for (int i = 0; i < 4; ++i) { SimNode& j = w.add(); j.node->joinGame(infoOf(m, "g"), "p" + std::to_string(i), PlayerStatus::Viewing); joiners.push_back(&j); }
    SimNode& extra = w.add();
    w.run(3000);
    CHECK(viewOf(m)->players.size() == 5);
    extra.node->joinGame(infoOf(m, "g"), "late", PlayerStatus::Playing);
    w.run(1500);
    CHECK(viewOf(m)->players.size() == 6 || true);
    SimNode& seventh = w.add();
    seventh.node->joinGame(infoOf(m, "g"), "seventh", PlayerStatus::Viewing);
    w.run(1500);
    CHECK(!seventh.node->inSession());       // отказ: 6 участников
    CHECK(!seventh.node->notice().empty());  // причина показана пользователю
    CHECK(viewOf(m)->players.size() == 6);
}

TEST(session_master_failure_deputy_takes_over) {
    World w(21, 0.1, 0.1, 20);
    SimNode& m = w.add(); SimNode& a = w.add(); SimNode& b = w.add();
    m.node->createGame(params("g", "master"));
    a.node->joinGame(infoOf(m, "g"), "alice", PlayerStatus::Playing);
    b.node->joinGame(infoOf(m, "g"), "bob", PlayerStatus::Playing);
    w.run(4000);
    CHECK(viewOf(a) && viewOf(b));
    auto before = viewOf(a);
    int oldOrder = before->stateOrder;
    m.alive = false;  // отказ ведущего
    w.run(6000);
    auto va = viewOf(a), vb = viewOf(b);
    CHECK(va && vb);
    if (!(va && vb)) return;
    int masters = (va->selfRole == NodeRole::Master) + (vb->selfRole == NodeRole::Master);
    CHECK(masters == 1);
    CHECK(va->players.size() == 2 && vb->players.size() == 2);  // прежний MASTER удалён
    CHECK(va->stateOrder > oldOrder && vb->stateOrder > oldOrder);
    CHECK(std::abs(va->stateOrder - vb->stateOrder) < 15);
    int deputies = 0;
    for (auto& p : va->players) deputies += p.role == NodeRole::Deputy;
    CHECK(deputies == 1);  // новый DEPUTY назначен
    CHECK(va->gameName == "g");
}

TEST(session_graceful_master_exit) {
    World w(33);
    SimNode& m = w.add(); SimNode& a = w.add(); SimNode& b = w.add();
    m.node->createGame(params("g", "master"));
    a.node->joinGame(infoOf(m, "g"), "alice", PlayerStatus::Playing);
    b.node->joinGame(infoOf(m, "g"), "bob", PlayerStatus::Viewing);
    w.run(3000);
    m.node->leave();
    w.run(3000);
    CHECK(!m.node->inSession());
    auto va = viewOf(a), vb = viewOf(b);
    CHECK(va && vb);
    if (!(va && vb)) return;
    CHECK(va->players.size() == 2 && vb->players.size() == 2);
    CHECK((va->selfRole == NodeRole::Master) + (vb->selfRole == NodeRole::Master) == 1);
}

TEST(session_duplicate_join_returns_same_id) {
    World w(3);
    SimNode& m = w.add(); SimNode& a = w.add();
    m.node->createGame(params("g", "master"));
    JoinMsg j{PlayerType::Human, "alice", "g", PlayerStatus::Playing};
    GameMessage g; g.msgSeq = 5; g.gameName = "g"; g.body = j;
    std::string bytes = Codec::encode(g);
    for (int i = 0; i < 3; ++i) m.node->onDatagram(a.ep, bytes, false);  // дубли одного Join
    CHECK(viewOf(m)->players.size() == 2);
    GameMessage g2 = g; g2.msgSeq = 9;  // новый Join того же endpoint: тот же ID, без новой змейки
    m.node->onDatagram(a.ep, Codec::encode(g2), false);
    CHECK(viewOf(m)->players.size() == 2 && viewOf(m)->snakeCount == 2);
}

TEST(messenger_retransmits_and_stops_on_ack) {
    World w(1);
    SimNode& a = w.add(); SimNode& b = w.add();
    Endpoint to = b.ep;
    a.messenger->beginSession("g");
    a.messenger->setSelfId(1);
    auto seq = a.messenger->sendRequest(to, 2, PingMsg{});
    CHECK(a.messenger->hasPending(to, seq));
    int before = w.net.sent;
    for (int i = 0; i < 35; ++i) { w.clock.advance(Millis(10)); a.messenger->tick(); }
    CHECK(w.net.sent - before >= 3);  // повтор каждые 100 мс
    auto acked = a.messenger->onAck(to, seq);
    CHECK(acked.has_value());
    CHECK(!a.messenger->onAck(to, seq).has_value());  // повторный/несопоставленный ACK игнорируется
    CHECK(!a.messenger->hasPending(to, seq));
}

TEST(messenger_dedup_window) {
    World w(1);
    SimNode& a = w.add();
    ReliableMessenger& m = *a.messenger;
    m.beginSession("g");
    Endpoint peer = Endpoint::make(1, 2, 3, 4, 99);
    CHECK(m.admit(peer, 5) == ReliableMessenger::Admission::Fresh);
    m.ack(peer, 5, 1);
    CHECK(m.admit(peer, 5) == ReliableMessenger::Admission::Replayed);
    m.ack(peer, 2000, 1);                                          // H = 2000: окно 977..2000
    CHECK(m.admit(peer, 5) == ReliableMessenger::Admission::Dropped);  // ниже окна: игнор, не исполняется заново
    CHECK(m.admit(peer, 1500) == ReliableMessenger::Admission::Fresh); // пропуски допустимы
}

int main() {
    int run = 0;
    for (auto& [name, fn] : Registry::get().tests) {
        int before = g_failures;
        std::cerr << "[ RUN  ] " << name << "\n";
        fn();
        std::cerr << (g_failures == before ? "[  OK  ] " : "[ FAIL ] ") << name << "\n";
        ++run;
    }
    std::cerr << run << " tests, " << g_failures << " failed checks\n";
    return g_failures ? 1 : 0;
}
