#pragma once
#include <map>
#include <optional>

#include "model/GameModel.hpp"
#include "session/ISessionController.hpp"

namespace snakes {

// Роль MASTER: единственный, кто считает состояние игры и рассылает его всем участникам.
// Принимает Join/Steer/PlayerStatusChange/Leave/Ping, назначает DEPUTY, объявляет игру в сети,
// удаляет потерянных участников и добровольно передаёт управление заместителю при выходе.
class MasterController final : public ISessionController {
public:
    MasterController(SessionServices& services, ISessionHost& host, MasterInit init);

    void start() override;
    void onMessage(const Endpoint& from, const proto::GameMessage& m) override;
    void onDiscover(const Endpoint& from) override;
    void onTick() override;
    void steer(Direction d) override;
    void requestStatus(PlayerStatus s) override;
    void leave() override;
    void toggleRobotInvite() override;
    std::optional<SessionView> view() const override;
    std::string describe() const override { return "MASTER"; }

private:
    const Participant* authenticate(const Endpoint& from, const proto::GameMessage& m) const;
    void handleJoin(const Endpoint& from, const proto::GameMessage& m);
    void handleAck(const Endpoint& from, const proto::GameMessage& m);
    void handleSteer(const Participant& p, const proto::GameMessage& m);
    void handleStatusChange(const Participant& p, const Endpoint& from, const proto::GameMessage& m);
    void handleLeave(const Participant& p, const Endpoint& from, const proto::GameMessage& m);

    void removeMember(std::int32_t id);
    void ensureDeputy();
    // Новый номер состояния + уведомления + рассылка всем участникам.
    void publishChange(bool announceMastership = false);
    void broadcastState();
    void sendStateTo(const Participant& p);
    void doStep();
    void announce();
    proto::AnnouncementMsg announcementMsg() const;
    void finishLeave();

    SessionServices& s_;
    ISessionHost& host_;
    MasterInit init_;
    GameModel model_;
    std::int32_t selfId_;
    TimePoint nextTick_;
    std::optional<TimePoint> lastAnnounce_;
    std::map<std::int32_t, std::int64_t> lastSteerSeq_;
    std::map<std::int32_t, std::int64_t> lastStatusSeq_;
    std::optional<std::int32_t> deputyNotice_;
    bool inviteServer_ = false;

    // Добровольный выход MASTER: State -> ACK, NodeRoleChange -> ACK, но не дольше тайм-аута связи.
    enum class LeavePhase { None, SendingState, SendingRole };
    LeavePhase leavePhase_ = LeavePhase::None;
    std::int64_t leaveSeq_ = -1;
    Endpoint leaveDeputy_;
    TimePoint leaveDeadline_;
};

}  // namespace snakes
