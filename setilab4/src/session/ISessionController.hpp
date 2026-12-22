#pragma once
#include <memory>
#include <optional>
#include <string>

#include "core/Endpoint.hpp"
#include "discovery/GameCatalog.hpp"
#include "proto/Messages.hpp"
#include "session/SessionServices.hpp"
#include "session/SessionView.hpp"

namespace snakes {

// Данные для перехода в роль NORMAL/DEPUTY после успешного подключения.
struct ReplicaInit {
    std::string gameName;
    GameConfig config;
    ModelSnapshot snapshot;
    Endpoint masterEndpoint;
    std::int32_t masterId = 0;
    std::int32_t selfId = 0;
};

// Данные для перехода в роль MASTER.
struct MasterInit {
    enum class Origin { NewGame, Failover, Handover } origin = Origin::NewGame;
    ModelSnapshot snapshot;
    std::int32_t selfId = 0;
    std::optional<std::int32_t> removeId;  // прежний MASTER, которого нужно удалить
    std::optional<std::int32_t> firstOrder;  // номер первого состояния (при добровольной передаче)
};

// Обратная связь контроллера с узлом (смена состояния, сообщения пользователю).
class ISessionHost {
public:
    virtual ~ISessionHost() = default;
    virtual void notify(const std::string& text, bool error) = 0;
    // Завершить сессию (возврат в лобби). Выполняется после возврата из обработчика.
    virtual void finish(const std::string& reason, bool error) = 0;
    virtual void becomeReplica(ReplicaInit init) = 0;
    virtual void becomeMaster(MasterInit init) = 0;
};

// Состояние узла в рамках игровой сессии (паттерн «Состояние»): подключение, участник, ведущий.
class ISessionController {
public:
    virtual ~ISessionController() = default;
    virtual void start() = 0;
    virtual void onMessage(const Endpoint& from, const proto::GameMessage& m) = 0;
    virtual void onAnnouncement(const Endpoint& from, const proto::GameAnnouncementDto& game) { (void)from; (void)game; }
    virtual void onDiscover(const Endpoint& from) { (void)from; }
    virtual void onTick() = 0;
    // Команды пользователя
    virtual void steer(Direction d) = 0;
    virtual void requestStatus(PlayerStatus s) = 0;
    virtual void leave() = 0;
    virtual void toggleRobotInvite() {}
    virtual std::optional<SessionView> view() const = 0;
    virtual bool connecting() const { return false; }
    virtual std::string describe() const = 0;
};

}  // namespace snakes
