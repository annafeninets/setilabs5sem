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

struct ReplicaInit {
    std::string gameName;
    GameConfig config;
    ModelSnapshot snapshot;
    Endpoint masterEndpoint;
    std::int32_t masterId = 0;
    std::int32_t selfId = 0;
};

struct MasterInit {
    enum class Origin { NewGame, Failover, Handover, Cheat } origin = Origin::NewGame;
    ModelSnapshot snapshot;
    std::int32_t selfId = 0;
    std::optional<std::int32_t> removeId;
    std::optional<std::int32_t> firstOrder;
};
class ISessionHost {
public:
    virtual ~ISessionHost() = default;
    virtual void notify(const std::string& text, bool error) = 0;
    virtual void finish(const std::string& reason, bool error) = 0;
    virtual void becomeReplica(ReplicaInit init) = 0;
    virtual void becomeMaster(MasterInit init) = 0;
};

class ISessionController {
public:
    virtual ~ISessionController() = default;
    virtual void start() = 0;
    virtual void onMessage(const Endpoint& from, const proto::GameMessage& m) = 0;
    virtual void onAnnouncement(const Endpoint& from, const proto::GameAnnouncementDto& game) { (void)from; (void)game; }
    virtual void onDiscover(const Endpoint& from) { (void)from; }
    virtual void onTick() = 0;
    virtual void steer(Direction d) = 0;
    virtual void requestStatus(PlayerStatus s) = 0;
    virtual void leave() = 0;
    virtual void toggleRobotInvite() {}
    virtual void cheatForceStep() {}
    virtual void cheatForceFood() {}
    virtual void cheatUsurpMaster() {}
    virtual std::optional<SessionView> view() const = 0;
    virtual bool connecting() const { return false; }
    virtual std::string describe() const = 0;
};

}