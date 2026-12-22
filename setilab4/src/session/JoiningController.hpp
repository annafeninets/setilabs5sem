#pragma once
#include <optional>
#include <string>

#include "session/ISessionController.hpp"

namespace snakes {

    class JoiningController final : public ISessionController {
    public:
        struct Target {
            std::string gameName;
            Endpoint master;
            std::string playerName;
            PlayerStatus status = PlayerStatus::Playing;
            std::optional<GameConfig> config;
        };

        JoiningController(SessionServices& services, ISessionHost& host, Target target);

        void start() override;
        void onMessage(const Endpoint& from, const proto::GameMessage& m) override;
        void onAnnouncement(const Endpoint& from, const proto::GameAnnouncementDto& game) override;
        void onTick() override;
        void steer(Direction) override {}
        void requestStatus(PlayerStatus) override {}
        void leave() override;
        std::optional<SessionView> view() const override { return std::nullopt; }
        bool connecting() const override { return true; }
        std::string describe() const override { return "JOINING"; }

    private:
        void sendJoin();
        void tryComplete();
        void fail(const std::string& text);
        void beginLeave(bool asError, std::string text);
        void finishLeave();

        SessionServices& s_;
        ISessionHost& host_;
        Target t_;
        std::int64_t joinSeq_ = -1;
        TimePoint attemptStart_;
        TimePoint lastHeard_;
        std::optional<TimePoint> recoveryStart_;
        std::optional<TimePoint> lastDiscover_;
        bool acked_ = false;
        std::int32_t selfId_ = 0;
        std::optional<std::int32_t> masterId_;
        std::optional<proto::GameStateDto> buffered_;
        std::optional<std::int32_t> bufferedReceiver_;
        bool leaving_ = false;
        std::int64_t leaveSeq_ = -1;
        TimePoint leaveDeadline_{};
        bool leaveAsError_ = false;
        std::string leaveText_;
    };

}
