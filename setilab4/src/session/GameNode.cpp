#include "session/GameNode.hpp"

#include "core/Utf8.hpp"
#include "model/StateMapper.hpp"
#include "session/JoiningController.hpp"
#include "session/MasterController.hpp"
#include "session/ReplicaController.hpp"

namespace snakes {

using namespace proto;

GameNode::GameNode(ReliableMessenger& messenger, ITransport& transport, const IClock& clock, IRandom& rng,
                   GameCatalog& catalog, DiscoveryService& discovery,
                   std::function<std::optional<Endpoint>()> courseServer)
    : messenger_(messenger), transport_(transport), clock_(clock), rng_(rng), catalog_(catalog),
      discovery_(discovery), courseServer_(courseServer),
      services_{messenger, transport, clock, rng, catalog, courseServer_} {}

static std::string validateNames(const std::string& player, const std::string& game) {
    if (player.empty() || player.size() > kMaxPlayerNameBytes || !isValidUtf8(player))
        return "Имя игрока: от 1 до 24 байт UTF-8";
    if (game.empty() || game.size() > kMaxGameNameBytes || !isValidUtf8(game))
        return "Имя игры: от 1 до 32 байт UTF-8";
    return "";
}

void GameNode::guarded(const std::function<void()>& fn) {
    try {
        fn();
    } catch (const ProtocolError& e) {
        pendingFinish_ = {std::string("Ошибка протокола: ") + e.what(), true};
    }
    applyTransition();
}

void GameNode::applyTransition() {
    if (pending_) {
        auto make = std::move(pending_);
        pending_ = nullptr;
        controller_ = make();
        if (controller_) guarded([&] { controller_->start(); });
        return;
    }
    if (pendingFinish_) {
        auto [reason, error] = *pendingFinish_;
        pendingFinish_.reset();
        controller_.reset();
        messenger_.endSession();
        currentGame_.clear();
        if (!reason.empty()) notify(reason, error);
    }
}

std::string GameNode::createGame(const NewGameParams& p) {
    if (controller_) return "Сначала выйдите из текущей игры";
    const std::string player = trim(p.playerName), game = trim(p.gameName);
    if (auto e = validateNames(player, game); !e.empty()) return e;
    std::string why;
    if (!p.config.validate(&why)) return "Параметры игры: " + why;
    messenger_.beginSession(game);
    GameModel model(game, p.config, rng_);
    auto res = model.addParticipant(player, Endpoint{}, PlayerType::Human, PlayerStatus::Playing, NodeRole::Master);
    if (res.failure != JoinFailure::None) {
        messenger_.endSession();
        switch (res.failure) {
            case JoinFailure::NoRoomForSnake: return "На поле нет свободного места для змейки";
            case JoinFailure::IdsExhausted: return "Исчерпан диапазон идентификаторов игроков";
            default: return "Не удалось создать игру";
        }
    }
    MasterInit init;
    init.origin = MasterInit::Origin::NewGame;
    init.snapshot = model.snapshot();
    init.selfId = res.id;
    currentGame_ = game;
    clearNotice();
    controller_ = std::make_unique<MasterController>(services_, *this, init);
    guarded([&] { controller_->start(); });
    return "";
}

std::string GameNode::createGameOnServer(const std::string& gameName, const std::string& playerName) {
    if (controller_) return "Сначала выйдите из текущей игры";
    auto server = courseServer_();
    if (!server) return "Адрес сервера курса ещё не определён (DNS)";
    GameInfo g;
    g.name = trim(gameName);
    g.master = *server;
    return joinGame(g, playerName, PlayerStatus::Playing);
}

std::string GameNode::joinGame(const GameInfo& game, const std::string& playerName, PlayerStatus status) {
    if (controller_) return "Сначала выйдите из текущей игры";
    const std::string player = trim(playerName);
    if (auto e = validateNames(player, game.name); !e.empty()) return e;
    messenger_.beginSession(game.name);
    JoiningController::Target t;
    t.gameName = game.name;
    t.master = game.master;
    t.playerName = player;
    t.status = status;
    if (game.config.validate() && game.participants > 0) t.config = game.config;
    currentGame_ = game.name;
    currentMaster_ = game.master;
    clearNotice();
    controller_ = std::make_unique<JoiningController>(services_, *this, t);
    guarded([&] { controller_->start(); });
    return "";
}

void GameNode::steer(Direction d) { if (controller_) guarded([&] { controller_->steer(d); }); }
void GameNode::requestStatus(PlayerStatus s) { if (controller_) guarded([&] { controller_->requestStatus(s); }); }
void GameNode::leave() { if (controller_) guarded([&] { controller_->leave(); }); }
void GameNode::toggleRobotInvite() { if (controller_) guarded([&] { controller_->toggleRobotInvite(); }); }
void GameNode::cheatForceStep() { if (controller_) guarded([&] { controller_->cheatForceStep(); }); }
void GameNode::cheatForceFood() { if (controller_) guarded([&] { controller_->cheatForceFood(); }); }
void GameNode::cheatUsurpMaster() { if (controller_) guarded([&] { controller_->cheatUsurpMaster(); }); }

void GameNode::onDatagram(const Endpoint& from, const std::string& data, bool viaMulticast) {
    auto msg = Codec::decode(data);
    if (!msg) return;
    guarded([&] {
        if (msg->is<AnnouncementMsg>()) {
            // Анонсы с разных интерфейсов одного узла (multicast loop) имеют разные source IP.
            // Для «своих» пакетов канонизируем endpoint, иначе в списке появляются дубли.
            Endpoint masterKey = transport_.isSelf(from) ? transport_.localEndpoint() : from;
            for (const auto& g : msg->as<AnnouncementMsg>().games) {
                if (!StateMapper::validAnnouncement(g)) continue;
                discovery_.onAnnouncement(masterKey, g);
                if (controller_) controller_->onAnnouncement(from, g);
            }
        } else if (msg->is<DiscoverMsg>()) {
            if (controller_) controller_->onDiscover(from);
        } else if (!viaMulticast && controller_) {
            controller_->onMessage(from, *msg);
        }
    });
}

void GameNode::tick() {
    guarded([&] {
        discovery_.tick();
        if (controller_) controller_->onTick();
        if (controller_ && !pending_ && !pendingFinish_) messenger_.tick();
    });
}

std::optional<SessionView> GameNode::view() const { return controller_ ? controller_->view() : std::nullopt; }

bool GameNode::isCurrentGame(const GameInfo& g) const {
    return controller_ && g.name == currentGame_ && (transport_.isSelf(g.master) || g.master == currentMaster_);
}

void GameNode::notify(const std::string& text, bool error) {
    notice_ = text;
    noticeError_ = error;
}

void GameNode::finish(const std::string& reason, bool error) { pendingFinish_ = {reason, error}; }

void GameNode::becomeReplica(ReplicaInit init) {
    currentMaster_ = init.masterEndpoint;
    pending_ = [this, init = std::move(init)]() -> std::unique_ptr<ISessionController> {
        return std::make_unique<ReplicaController>(services_, *this, init);
    };
}

void GameNode::becomeMaster(MasterInit init) {
    pending_ = [this, init = std::move(init)]() -> std::unique_ptr<ISessionController> {
        return std::make_unique<MasterController>(services_, *this, init);
    };
}

}