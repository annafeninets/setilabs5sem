#pragma once
// Фасад приложения для интерфейса: создать/найти/присоединиться/играть/смотреть/выйти.
// Держит текущий контроллер сессии и меняет его при смене роли (Join -> NORMAL/DEPUTY -> MASTER).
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

    // ---- команды пользователя ----
    // Возвращает текст ошибки валидации или пустую строку.
    std::string createGame(const NewGameParams& p);                      // я — MASTER
    std::string createGameOnServer(const std::string& gameName, const std::string& playerName);
    std::string joinGame(const GameInfo& game, const std::string& playerName, PlayerStatus status);
    void steer(Direction d);
    void requestStatus(PlayerStatus s);
    void leave();                  // полный выход (не то же самое, что «смотреть»)
    void toggleRobotInvite();

    // ---- вход событий ----
    void onDatagram(const Endpoint& from, const std::string& data, bool viaMulticast);
    void tick();

    // ---- состояние для интерфейса ----
    bool inSession() const { return controller_ != nullptr; }
    bool connecting() const { return controller_ && controller_->connecting(); }
    std::optional<SessionView> view() const;
    std::string roleName() const { return controller_ ? controller_->describe() : "-"; }
    // Последнее сообщение для пользователя (ошибка или информация); очищается через clearNotice().
    const std::string& notice() const { return notice_; }
    bool noticeIsError() const { return noticeError_; }
    void clearNotice() { notice_.clear(); }
    std::vector<GameInfo> games() const { return catalog_.list(); }
    bool isCurrentGame(const GameInfo& g) const;
    const std::string& currentGameName() const { return currentGame_; }

    // ---- ISessionHost ----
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
    std::function<std::unique_ptr<ISessionController>()> pending_;  // отложенная смена контроллера
    std::optional<std::pair<std::string, bool>> pendingFinish_;
    std::string notice_;
    bool noticeError_ = false;
    std::string currentGame_;
    Endpoint currentMaster_;
};

}  // namespace snakes
