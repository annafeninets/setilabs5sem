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

void JoiningController::fail(const std::string& text) {
    if (acked_) s_.messenger.sendRequest(t_.master, masterId_, LeaveMsg{});
    host_.finish(text, true);
}

void JoiningController::onMessage(const Endpoint& from, const GameMessage& m) {
    if (from != t_.master || !m.gameName || *m.gameName != t_.gameName) return;
    if (m.senderId && masterId_ && *m.senderId != *masterId_) return;
    lastHeard_ = s_.clock.now();
    if (acked_) s_.messenger.noteHeard(from);

    if (m.is<AckMsg>()) {
        if (acked_ || m.msgSeq != joinSeq_ || !m.receiverId) return;
        if (bufferedReceiver_ && *bufferedReceiver_ != *m.receiverId) { fail("Ведущий выдал несогласованные идентификаторы"); return; }
        if (!s_.messenger.onAck(from, m.msgSeq)) return;
        acked_ = true;
        selfId_ = *m.receiverId;
        masterId_ = m.senderId;
        s_.messenger.setSelfId(selfId_);
        s_.messenger.watch(from, masterId_);
        tryComplete();
        return;
    }
    if (m.is<ErrorMsg>()) {
        const ErrorMsg& e = m.as<ErrorMsg>();
        if (e.requestSeq != joinSeq_ || acked_) return;
        if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;
        s_.messenger.ack(from, m.msgSeq, masterId_);
        s_.messenger.unwatch(from);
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
                for (const auto& p : st.players) if (p.id == *m.receiverId) known = true;
                if (!known) return;
            }
            if (!buffered_ || st.stateOrder > buffered_->stateOrder) {
                buffered_ = st;
                bufferedReceiver_ = m.receiverId;
            }
        }
        s_.messenger.ack(from, m.msgSeq, masterId_);
        if (m.is<StateMsg>()) tryComplete();
    }
}

void JoiningController::onAnnouncement(const Endpoint& from, const GameAnnouncementDto& game) {
    if (from != t_.master || game.gameName != t_.gameName || !StateMapper::validAnnouncement(game)) return;
    if (!t_.config) {
        t_.config = game.config;
        tryComplete();
    }
}

void JoiningController::tryComplete() {
    if (!acked_ || !t_.config || !buffered_) return;
    std::string why;
    auto snap = StateMapper::fromDto(*buffered_, t_.gameName, *t_.config, t_.master, &why);
    if (!snap) { fail("Некорректное состояние игры: " + why); return; }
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
    if (acked_) {
        if (!t_.config) {
            if (!lastDiscover_ || now - *lastDiscover_ >= Millis(timing::kJoinDiscoverPeriodMs)) {
                lastDiscover_ = now;
                s_.messenger.sendDatagram(t_.master, DiscoverMsg{});
            }
            if (now - attemptStart_ >= Millis(timing::kJoinConfigTimeoutMs)) fail("Не получена конфигурация игры за 5 секунд");
        } else if (now - lastHeard_ >= Millis(timing::kPeerTimeoutMs)) {
            fail("Ведущий недоступен");
        }
        return;
    }
    if (now - attemptStart_ >= Millis(timing::kJoinConfigTimeoutMs)) { fail("Не удалось подключиться к игре: нет ответа"); return; }
    if (now - lastHeard_ >= Millis(timing::kPeerTimeoutMs)) {
        if (!recoveryStart_) recoveryStart_ = now;
        for (const GameInfo& g : s_.catalog.findByName(t_.gameName)) {
            if (g.master == t_.master) continue;
            s_.messenger.retarget(t_.master, g.master, std::nullopt);  // тот же Join, тот же номер
            t_.master = g.master;
            t_.config = g.config;
            attemptStart_ = lastHeard_ = now;
            recoveryStart_.reset();
            return;
        }
        if (now - *recoveryStart_ >= Millis(timing::kMasterRecoveryMs)) fail("Ведущий недоступен, новая игра с таким именем не найдена");
    }
}

void JoiningController::leave() {
    s_.messenger.unwatch(t_.master);
    if (acked_) s_.messenger.sendRequest(t_.master, masterId_, LeaveMsg{});
    host_.finish("Подключение отменено", false);
}

}