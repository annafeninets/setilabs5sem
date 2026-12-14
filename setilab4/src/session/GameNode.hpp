#pragma once
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "discovery/DiscoveryService.hpp"
#include "session/ISessionController.hpp"

namespace snakes {

struct NewGameParams {
    std::string gameName;
    std::string playerName;
    GameConfig config;
};

class GameNode final : public ISessionHost {
public:
    GameNode(ReliableMessenger& messenger, ITransport& transport, const IClock& clock, IRandom& rng,
             GameCatalog& catalog, DiscoveryService& discovery, std::function<std::optional<Endpoint>()> courseServer);

    std::string createGame(const NewGameParams& p);
    std::string createGameOnServer(const std::string& gameName, const std::string& playerName);
    std::string joinGame(const GameInfo& game, const std::string& playerName, PlayerStatus status);
    void steer(Direction d);
    void requestStatus(PlayerStatus s);
    void leave();
    void toggleRobotInvite();
    void cheatForceStep();
    void cheatForceFood();
    void cheatUsurpMaster();

    void onDatagram(const Endpoint& from, const std::string& data, bool viaMulticast);
    void tick();

    bool inSession() const { return controller_ != nullptr; }
    bool connecting() const { return controller_ && controller_->connecting(); }
    std::optional<SessionView> view() const;
    int pathMtu() const { return transport_.pathMtu(); }
    std::size_t maxPacketBytes() const { return transport_.maxDatagramBytes(); }
    std::string roleName() const { return controller_ ? controller_->describe() : "-"; }
    const std::string& notice() const { return notice_; }
    bool noticeIsError() const { return noticeError_; }
    void clearNotice() { notice_.clear(); }
    std::vector<GameInfo> games() const { return catalog_.list(); }
    bool isCurrentGame(const GameInfo& g) const;
    const std::string& currentGameName() const { return currentGame_; }

    void notify(const std::string& text, bool error) override;
    void finish(const std::string& reason, bool error) override;
    void becomeReplica(ReplicaInit init) override;
    void becomeMaster(MasterInit init) override;

private:
    void applyTransition();
    void guarded(const std::function<void()>& fn);

    ReliableMessenger& messenger_;
    ITransport& transport_;
    const IClock& clock_;
    IRandom& rng_;
    GameCatalog& catalog_;
    DiscoveryService& discovery_;
    std::function<std::optional<Endpoint>()> courseServer_;
    SessionServices services_;

    std::unique_ptr<ISessionController> controller_;
    std::function<std::unique_ptr<ISessionController>()> pending_;
    std::optional<std::pair<std::string, bool>> pendingFinish_;
    std::string notice_;
    bool noticeError_ = false;
    std::string currentGame_;
    Endpoint currentMaster_;
};

}