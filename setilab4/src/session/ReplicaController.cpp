#include "session/ReplicaController.hpp"

#include "model/StateMapper.hpp"

namespace snakes {

using namespace proto;

ReplicaController::ReplicaController(SessionServices& services, ISessionHost& host, ReplicaInit init)
    : s_(services), host_(host), init_(init), model_(GameModel::fromSnapshot(init.snapshot, services.rng)),
      gameName_(init.gameName), config_(init.config), masterEp_(init.masterEndpoint), masterId_(init.masterId),
      selfId_(init.selfId), lastOrder_(init.snapshot.stateOrder) {}

void ReplicaController::start() {
    s_.messenger.setSelfId(selfId_);
    s_.messenger.watch(masterEp_, masterId_);
    if (const Participant* me = model_.find(selfId_)) role_ = me->role;
}

bool ReplicaController::fromMasterValid(const GameMessage& m) const {
    return m.gameName && *m.gameName == gameName_ && m.senderId && *m.senderId == masterId_ && m.receiverId &&
           *m.receiverId == selfId_;
}

void ReplicaController::onMessage(const Endpoint& from, const GameMessage& m) {
    if (from != masterEp_) {
        // Единственное сообщение не от MASTER, которое мы принимаем: заявка DEPUTY на управление при failover.
        if (m.is<NodeRoleChangeMsg>()) handleDeputyClaim(from, m);
        return;  // пакеты прежнего MASTER после переключения игнорируются
    }
    if (!fromMasterValid(m)) return;
    s_.messenger.noteHeard(from);

    if (m.is<AckMsg>()) {
        auto acked = s_.messenger.onAck(from, m.msgSeq);
        if (acked && leaving_ && acked->msgSeq == leaveSeq_) host_.finish("Вы вышли из игры", false);
        return;
    }
    if (!requiresAck(m.body)) return;
    if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;

    if (m.is<PingMsg>()) {
        s_.messenger.ack(from, m.msgSeq, masterId_);
    } else if (m.is<StateMsg>()) {
        handleState(m);
    } else if (m.is<NodeRoleChangeMsg>()) {
        handleRoleChange(from, m);
    } else if (m.is<ErrorMsg>()) {
        handleError(m);
    }
    // Join/Steer/PlayerStatusChange/Leave от MASTER не принимаются (обратное направление игнорируется)
}

void ReplicaController::handleState(const GameMessage& m) {
    const GameStateDto& st = m.as<StateMsg>().state;
    if (st.stateOrder <= lastOrder_) {  // устаревший снимок: подтверждается, но не применяется
        s_.messenger.ack(masterEp_, m.msgSeq, masterId_);
        return;
    }
    std::string why;
    auto snap = StateMapper::fromDto(st, gameName_, config_, masterEp_, &why);
    if (!snap) return;  // некорректное состояние: игнорируем без подтверждения
    const Participant* master = nullptr;
    const Participant* me = nullptr;
    for (const auto& p : snap->participants) {
        if (p.role == NodeRole::Master) master = &p;
        if (p.id == selfId_) me = &p;
    }
    if (!master || master->id != masterId_) return;
    s_.messenger.ack(masterEp_, m.msgSeq, masterId_);
    if (!me) {
        host_.finish("Ведущий исключил вас из игры (потеряна связь)", true);
        return;
    }
    model_ = GameModel::fromSnapshot(*snap, s_.rng);
    lastOrder_ = st.stateOrder;
    role_ = me->role == NodeRole::Master ? NodeRole::Normal : me->role;
    provisionalMaster_ = false;
    // Запрос статуса подтверждён (ACK пришёл): фактический статус теперь задаёт этот снимок.
    if (statusSeq_ && !s_.messenger.hasPending(masterEp_, *statusSeq_)) {
        statusSeq_.reset();
        statusPending_ = false;
    }
}

void ReplicaController::handleRoleChange(const Endpoint& from, const GameMessage& m) {
    const NodeRoleChangeMsg& n = m.as<NodeRoleChangeMsg>();
    const bool stale = n.stateOrder < lastOrder_;  // устаревшее уведомление подтверждается без применения
    s_.messenger.ack(from, m.msgSeq, masterId_);
    if (stale) return;
    if (n.receiverRole && *n.receiverRole == NodeRole::Deputy) {
        role_ = NodeRole::Deputy;
        model_.setRole(selfId_, NodeRole::Deputy);
    } else if (n.senderRole && *n.senderRole == NodeRole::Normal && n.receiverRole && *n.receiverRole == NodeRole::Master) {
        // Добровольная передача управления от выходящего MASTER. Принимает только известный DEPUTY.
        if (role_ == NodeRole::Deputy) promote(MasterInit::Origin::Handover, n.stateOrder);
    }
}

void ReplicaController::handleError(const GameMessage& m) {
    const ErrorMsg& e = m.as<ErrorMsg>();
    s_.messenger.ack(masterEp_, m.msgSeq, masterId_);
    if (statusSeq_ && e.requestSeq == *statusSeq_) {
        statusSeq_.reset();
        statusPending_ = false;
    }
    host_.notify(e.message, true);
}

void ReplicaController::handleDeputyClaim(const Endpoint& from, const GameMessage& m) {
    // Только известный DEPUTY может объявить себя MASTER (sender_role = MASTER).
    const NodeRoleChangeMsg& n = m.as<NodeRoleChangeMsg>();
    if (!n.senderRole || *n.senderRole != NodeRole::Master) return;
    if (!m.gameName || *m.gameName != gameName_ || !m.senderId || !m.receiverId || *m.receiverId != selfId_) return;
    const Participant* deputy = model_.findByRole(NodeRole::Deputy);
    if (!deputy || deputy->endpoint != from || deputy->id != *m.senderId || deputy->id == selfId_) return;
    if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;
    s_.messenger.ack(from, m.msgSeq, deputy->id);
    switchMaster(from, deputy->id);
    if (n.receiverRole && *n.receiverRole == NodeRole::Deputy) {
        role_ = NodeRole::Deputy;
        model_.setRole(selfId_, NodeRole::Deputy);
    }
}

// ------------------------------------------------------------------ потеря MASTER

void ReplicaController::switchMaster(const Endpoint& newEp, std::int32_t newId) {
    const Endpoint old = masterEp_;
    s_.messenger.retarget(old, newEp, newId);  // неподтверждённые запросы продолжают повторяться новому MASTER
    s_.messenger.unwatch(old);
    s_.messenger.watch(newEp, newId);
    masterEp_ = newEp;
    masterId_ = newId;
    lastOrder_ = -1;  // нумерация новому MASTER продолжается от его копии, а не от нашей
    statusSeq_.reset();
}

void ReplicaController::promote(MasterInit::Origin origin, std::optional<std::int32_t> firstOrder) {
    MasterInit mi;
    mi.origin = origin;
    mi.snapshot = model_.snapshot();
    mi.selfId = selfId_;
    mi.removeId = masterId_;
    mi.firstOrder = firstOrder;
    s_.messenger.unwatch(masterEp_);
    host_.becomeMaster(std::move(mi));
}

void ReplicaController::masterLost() {
    if (leaving_) {  // выходим, результат Leave не важен
        host_.finish("Вы вышли из игры", false);
        return;
    }
    if (role_ == NodeRole::Deputy) {
        host_.notify("Ведущий недоступен: вы становитесь ведущим", false);
        promote(MasterInit::Origin::Failover, std::nullopt);
        return;
    }
    const Participant* deputy = model_.findByRole(NodeRole::Deputy);
    if (provisionalMaster_ || !deputy || !deputy->endpoint.isSet() || deputy->id == selfId_) {
        host_.finish("Ведущий недоступен, а заместитель не отвечает: игра завершена", true);
        return;
    }
    host_.notify("Ведущий недоступен: переключаемся на заместителя", false);
    provisionalMaster_ = true;
    switchMaster(deputy->endpoint, deputy->id);
}

void ReplicaController::onTick() {
    const TimePoint now = s_.clock.now();
    if (leaving_ && now >= leaveDeadline_) {
        host_.finish("Вы вышли из игры", false);
        return;
    }
    for (const Endpoint& lost : s_.messenger.lostPeers()) {
        if (lost == masterEp_) { masterLost(); return; }
    }
}

// ------------------------------------------------------------------ команды

void ReplicaController::steer(Direction d) {
    if (leaving_) return;
    const Participant* me = model_.find(selfId_);
    if (!me || me->status != PlayerStatus::Playing || !model_.snakeOf(selfId_)) return;
    s_.messenger.sendRequest(masterEp_, masterId_, SteerMsg{d});
}

void ReplicaController::requestStatus(PlayerStatus st) {
    if (leaving_) return;
    statusPending_ = true;
    statusSeq_ = s_.messenger.sendRequest(masterEp_, masterId_, PlayerStatusChangeMsg{st});
}

void ReplicaController::leave() {
    if (leaving_) return;
    leaving_ = true;
    leaveSeq_ = s_.messenger.sendRequest(masterEp_, masterId_, LeaveMsg{});
    leaveDeadline_ = s_.clock.now() + Millis(1000);  // не получив ACK, всё равно закрываемся
}

std::optional<SessionView> ReplicaController::view() const {
    SessionView v = buildView(model_, selfId_);
    v.statusRequestPending = statusPending_;
    v.leaving = leaving_;
    return v;
}

}  // namespace snakes
