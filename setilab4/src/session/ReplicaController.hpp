#pragma once
#include <optional>

#include "model/GameModel.hpp"
#include "session/ISessionController.hpp"

namespace snakes {

    class ReplicaController final : public ISessionController {
    public:
        ReplicaController(SessionServices& services, ISessionHost& host, ReplicaInit init);

        void start() override;
        void onMessage(const Endpoint& from, const proto::GameMessage& m) override;
        void onTick() override;
        void steer(Direction d) override;
        void requestStatus(PlayerStatus s) override;
        void leave() override;
        void cheatForceStep() override;
        void cheatForceFood() override;
        void cheatUsurpMaster() override;
        std::optional<SessionView> view() const override;
        std::string describe() const override { return role_ == NodeRole::Deputy ? "DEPUTY" : "NORMAL"; }

    private:
        bool fromMasterValid(const proto::GameMessage& m) const;
        void handleState(const proto::GameMessage& m);
        void handleRoleChange(const Endpoint& from, const proto::GameMessage& m);
        void handleError(const proto::GameMessage& m);
        void handleDeputyClaim(const Endpoint& from, const proto::GameMessage& m);
        void masterLost();
        void switchMaster(const Endpoint& newEndpoint, std::int32_t newMasterId);
        void promote(MasterInit::Origin origin, std::optional<std::int32_t> firstOrder);

        SessionServices& s_;
        ISessionHost& host_;
        ReplicaInit init_;
        GameModel model_;
        std::string gameName_;
        GameConfig config_;
        Endpoint masterEp_;
        std::int32_t masterId_;
        std::int32_t selfId_;
        NodeRole role_ = NodeRole::Normal;
        std::int32_t lastOrder_;
        bool provisionalMaster_ = false;
        std::optional<TimePoint> failoverDeadline_;
        bool statusPending_ = false;
        std::optional<std::int64_t> statusSeq_;
        std::optional<TimePoint> statusDeadline_;
        bool leaving_ = false;
        std::int64_t leaveSeq_ = -1;
        TimePoint leaveDeadline_;
    };

}