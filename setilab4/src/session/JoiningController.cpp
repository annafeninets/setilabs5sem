#include "core/Types.hpp"
#include "session/JoiningController.hpp"

#include "model/StateMapper.hpp"

namespace snakes {

using namespace proto;

JoiningController::JoiningController(SessionServices& services, ISessionHost& host, Target target)
    : s_(services), host_(host), t_(std::move(target)) {}

void JoiningController::start() {
    attemptStart_ = lastHeard_ = s_.clock.now();
    sendJoin();
}

void JoiningController::sendJoin() {
    JoinMsg j;
    j.playerName = t_.playerName;
    j.gameName = t_.gameName;
    j.requestedStatus = t_.status;
    joinSeq_ = s_.messenger.sendRequest(t_.master, std::nullopt, j);
}

void JoiningController::beginLeave(bool asError, std::string text) {
    if (leaving_) return;
    leaveAsError_ = asError;
    leaveText_ = std::move(text);
    if (!acked_) {
        s_.messenger.unwatch(t_.master);
        s_.messenger.dropPending(t_.master);
        host_.finish(leaveText_, leaveAsError_);
        return;
    }
    leaving_ = true;
    leaveSeq_ = s_.messenger.sendRequest(t_.master, masterId_, LeaveMsg{});
    leaveDeadline_ = s_.clock.now() + Millis(timing::kLeaveGraceMs);
}

void JoiningController::finishLeave() {
    s_.messenger.unwatch(t_.master);
    s_.messenger.dropPending(t_.master);
    host_.finish(leaveText_.empty() ? "Подключение отменено" : leaveText_, leaveAsError_);
}

void JoiningController::fail(const std::string& text) {
    beginLeave(true, text);
}

void JoiningController::onMessage(const Endpoint& from, const GameMessage& m) {
    if (from != t_.master || !m.gameName || *m.gameName != t_.gameName) return;
    if (m.senderId && masterId_ && *m.senderId != *masterId_) return;

    if (m.is<AckMsg>()) {
        if (leaving_) {
            auto acked = s_.messenger.onAck(from, m.msgSeq);
            if (acked && acked->msgSeq == leaveSeq_) finishLeave();
            return;
        }
        if (acked_ || m.msgSeq != joinSeq_ || !m.receiverId) return;
        if (bufferedReceiver_ && *bufferedReceiver_ != *m.receiverId) {
            fail("Ведущий выдал несогласованные идентификаторы");
            return;
        }
        if (!s_.messenger.onAck(from, m.msgSeq)) return;
        lastHeard_ = s_.clock.now();
        acked_ = true;
        selfId_ = *m.receiverId;
        masterId_ = m.senderId;
        s_.messenger.setSelfId(selfId_);
        s_.messenger.watch(from, masterId_);
        s_.messenger.noteHeard(from);
        tryComplete();
        return;
    }
    if (leaving_) return;
    if (m.is<ErrorMsg>()) {
        const ErrorMsg& e = m.as<ErrorMsg>();
        if (e.requestSeq != joinSeq_ || acked_) return;
        if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;
        lastHeard_ = s_.clock.now();
        s_.messenger.ack(from, m.msgSeq, m.senderId);
        s_.messenger.unwatch(from);
        s_.messenger.dropPending(from);
        host_.finish(e.message, true);
        return;
    }
    if (!requiresAck(m.body)) return;
    if (m.is<PingMsg>() || m.is<StateMsg>()) {
        if (acked_ && (!m.receiverId || *m.receiverId != selfId_)) return;
        if (!acked_ && !m.receiverId) return;
        if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;

        if (m.is<StateMsg>()) {
            const GameStateDto& st = m.as<StateMsg>().state;
            if (!acked_) {
                bool known = false;
                for (const auto& p : st.players) {
                    if (p.id != *m.receiverId) continue;
                    if (p.ipAddress && p.port && *p.port >= 1 && *p.port <= 65535) {
                        if (auto ip = Endpoint::parseIp(*p.ipAddress)) {
                            Endpoint claimed{*ip, static_cast<std::uint16_t>(*p.port)};
                            if (s_.transport.isSelf(claimed)) known = true;
                        }
                    } else {
                        known = true;
                    }
                    break;
                }
                if (!known) return;
            }
            lastHeard_ = s_.clock.now();
            if (!buffered_ || st.stateOrder > buffered_->stateOrder) {
                buffered_ = st;
                bufferedReceiver_ = m.receiverId;
            }
        } else {
            lastHeard_ = s_.clock.now();
        }

        const auto prevSelf = s_.messenger.selfId();
        if (!acked_ && m.receiverId) s_.messenger.setSelfId(*m.receiverId);
        const std::optional<std::int32_t> ackTo = m.senderId ? m.senderId : masterId_;
        s_.messenger.ack(from, m.msgSeq, ackTo);
        if (!acked_) s_.messenger.setSelfId(prevSelf);

        if (acked_) s_.messenger.noteHeard(from);
        if (m.is<StateMsg>()) tryComplete();
    }
}

void JoiningController::onAnnouncement(const Endpoint& from, const GameAnnouncementDto& game) {
    if (leaving_) return;
    if (from != t_.master || game.gameName != t_.gameName || !StateMapper::validAnnouncement(game)) return;
    if (!t_.config) {
        t_.config = game.config;
        tryComplete();
    }
}

void JoiningController::tryComplete() {
    if (leaving_ || !acked_ || !t_.config || !buffered_) return;
    std::string why;
    auto snap = StateMapper::fromDto(*buffered_, t_.gameName, *t_.config, t_.master, &why);
    if (!snap) {
        buffered_.reset();
        bufferedReceiver_.reset();
        return;
    }
    ReplicaInit init;
    init.gameName = t_.gameName;
    init.config = *t_.config;
    init.snapshot = *snap;
    init.masterEndpoint = t_.master;
    init.selfId = selfId_;
    for (const auto& p : snap->participants) if (p.role == NodeRole::Master) init.masterId = p.id;
    if (!snap->participants.empty() && !masterId_) masterId_ = init.masterId;
    host_.becomeReplica(std::move(init));
}

void JoiningController::onTick() {
    const TimePoint now = s_.clock.now();
    if (leaving_) {
        if (now >= leaveDeadline_) finishLeave();
        return;
    }
    if (acked_) {
        // #21: 1s peer timeout while waiting for config too
        if (now - lastHeard_ >= Millis(timing::kPeerTimeoutMs)) {
            fail("Ведущий недоступен");
            return;
        }
        if (!t_.config) {
            if (!lastDiscover_ || now - *lastDiscover_ >= Millis(timing::kJoinDiscoverPeriodMs)) {
                lastDiscover_ = now;
                s_.messenger.sendDatagram(t_.master, DiscoverMsg{});
            }
            if (now - attemptStart_ >= Millis(timing::kJoinConfigTimeoutMs))
                fail("Не получена конфигурация игры за 5 секунд");
        }
        return;
    }
    if (now - attemptStart_ >= Millis(timing::kJoinConfigTimeoutMs)) {
        fail("Не удалось подключиться к игре: нет ответа");
        return;
    }
    if (now - lastHeard_ >= Millis(timing::kPeerTimeoutMs)) {
        if (!recoveryStart_) recoveryStart_ = now;
        for (const GameInfo& g : s_.catalog.findByName(t_.gameName)) {
            if (g.master == t_.master) continue;
            const Endpoint old = t_.master;
            s_.messenger.retarget(old, g.master, std::nullopt);
            s_.messenger.unwatch(old);
            t_.master = g.master;
            if (g.config.validate()) t_.config = g.config;
            buffered_.reset();
            bufferedReceiver_.reset();
            attemptStart_ = lastHeard_ = now;
            recoveryStart_.reset();
            return;
        }
        if (now - *recoveryStart_ >= Millis(timing::kMasterRecoveryMs))
            fail("Ведущий недоступен, новая игра с таким именем не найдена");
    }
}

void JoiningController::leave() {
    beginLeave(false, "Подключение отменено");
}

}