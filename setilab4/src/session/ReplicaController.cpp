#include "session/ReplicaController.hpp"
#include "core/Types.hpp"
#include "model/StateMapper.hpp"

namespace snakes {
using namespace proto;

ReplicaController::ReplicaController(SessionServices& services, ISessionHost& host, ReplicaInit init)
    : s_(services),
      host_(host),
      init_(init),
      model_(GameModel::fromSnapshot(init.snapshot, services.rng)),
      gameName_(init.gameName),
      config_(init.config),
      masterEp_(init.masterEndpoint),
      masterId_(init.masterId),
      selfId_(init.selfId),
      lastOrder_(init.snapshot.stateOrder) {}

void ReplicaController::start() {
    s_.messenger.setSelfId(selfId_);
    s_.messenger.watch(masterEp_, masterId_);
    if (const Participant* me = model_.find(selfId_)) role_ = me->role;
}

bool ReplicaController::fromMasterValid(const GameMessage& m) const {
    return m.gameName && *m.gameName == gameName_ &&
           m.senderId && *m.senderId == masterId_ &&
           m.receiverId && *m.receiverId == selfId_;
}

void ReplicaController::onMessage(const Endpoint& from, const GameMessage& m) {
    if (from != masterEp_) {
        if (m.is<NodeRoleChangeMsg>()) {
            handleDeputyClaim(from, m);
        } else if (m.is<StateMsg>() && m.gameName && *m.gameName == gameName_ &&
                   m.senderId && m.receiverId && *m.receiverId == selfId_) {
            const Participant* deputy = model_.findByRole(NodeRole::Deputy);
            if (deputy && deputy->id == *m.senderId && deputy->id != selfId_) {
                if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;
                switchMaster(from, deputy->id);
                s_.messenger.noteHeard(from);
                handleState(m);
            }
        }
        return;
    }

    if (!fromMasterValid(m)) return;
    s_.messenger.noteHeard(from);

    if (m.is<AckMsg>()) {
        auto acked = s_.messenger.onAck(from, m.msgSeq);
        if (acked && leaving_ && acked->msgSeq == leaveSeq_)
            host_.finish("Вы вышли из игры", false);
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
}

void ReplicaController::handleState(const GameMessage& m) {
    const GameStateDto& st = m.as<StateMsg>().state;

    if (st.stateOrder <= lastOrder_) {
        s_.messenger.ack(masterEp_, m.msgSeq, masterId_);
        return;
    }

    std::string why;
    auto snap = StateMapper::fromDto(st, gameName_, config_, masterEp_, &why);
    if (!snap) {
        s_.messenger.ack(masterEp_, m.msgSeq, masterId_);
        return;
    }

    const Participant* master = nullptr;
    const Participant* me = nullptr;
    for (const auto& p : snap->participants) {
        if (p.role == NodeRole::Master) master = &p;
        if (p.id == selfId_) me = &p;
    }

    if (!master || master->id != masterId_) {
        s_.messenger.ack(masterEp_, m.msgSeq, masterId_);
        return;
    }

    s_.messenger.ack(masterEp_, m.msgSeq, masterId_);

    if (!me) {
        host_.finish("Ведущий исключил вас из игры (потеряна связь)", true);
        return;
    }

    model_ = GameModel::fromSnapshot(*snap, s_.rng);
    lastOrder_ = st.stateOrder;
    role_ = me->role == NodeRole::Master ? NodeRole::Normal : me->role;
    provisionalMaster_ = false;
    failoverDeadline_.reset();

    if (statusSeq_ && !s_.messenger.hasPending(masterEp_, *statusSeq_)) {
        statusSeq_.reset();
        statusPending_ = false;
        statusDeadline_.reset();
    }
}

void ReplicaController::handleRoleChange(const Endpoint& from, const GameMessage& m) {
    const NodeRoleChangeMsg& n = m.as<NodeRoleChangeMsg>();
    const bool stale = n.stateOrder < lastOrder_;
    s_.messenger.ack(from, m.msgSeq, masterId_);
    if (stale) return;

    if (n.receiverRole && *n.receiverRole == NodeRole::Deputy) {
        role_ = NodeRole::Deputy;
        model_.setRole(selfId_, NodeRole::Deputy);
    } else if (n.senderRole && *n.senderRole == NodeRole::Normal &&
               n.receiverRole && *n.receiverRole == NodeRole::Master) {
        if (role_ == NodeRole::Deputy)
            promote(MasterInit::Origin::Handover, n.stateOrder);
    }
}

void ReplicaController::handleError(const GameMessage& m) {
    const ErrorMsg& e = m.as<ErrorMsg>();
    s_.messenger.ack(masterEp_, m.msgSeq, masterId_);

    if (statusSeq_ && e.requestSeq == *statusSeq_) {
        statusSeq_.reset();
        statusPending_ = false;
        statusDeadline_.reset();
    }

    host_.notify(e.message, true);
}

void ReplicaController::handleDeputyClaim(const Endpoint& from, const GameMessage& m) {
    const NodeRoleChangeMsg& n = m.as<NodeRoleChangeMsg>();

    if (!n.senderRole || *n.senderRole != NodeRole::Master) return;
    if (n.stateOrder < lastOrder_) return;
    if (!m.gameName || *m.gameName != gameName_ ||
        !m.senderId || !m.receiverId || *m.receiverId != selfId_) return;

    const Participant* deputy = model_.findByRole(NodeRole::Deputy);
    if (!deputy || deputy->id != *m.senderId || deputy->id == selfId_) return;

    if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;

    s_.messenger.ack(from, m.msgSeq, deputy->id);
    switchMaster(from, deputy->id);
    s_.messenger.noteHeard(from);
    // The role announcement starts failover; the full StateMsg confirms it.
    provisionalMaster_ = true;
    failoverDeadline_ = s_.clock.now() + Millis(3 * timing::kPeerTimeoutMs);

    if (n.receiverRole && *n.receiverRole == NodeRole::Deputy) {
        role_ = NodeRole::Deputy;
        model_.setRole(selfId_, NodeRole::Deputy);
    }
}

void ReplicaController::switchMaster(const Endpoint& newEp, std::int32_t newId) {
    const Endpoint old = masterEp_;

    s_.messenger.retarget(old, newEp, newId);
    s_.messenger.unwatch(old);
    s_.messenger.watch(newEp, newId);
    s_.messenger.noteHeard(newEp);

    masterEp_ = newEp;
    masterId_ = newId;

    statusSeq_.reset();
    statusPending_ = false;
    statusDeadline_.reset();

    s_.messenger.sendRequest(newEp, newId, PingMsg{});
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
    if (leaving_) {
        host_.finish("Вы вышли из игры", false);
        return;
    }

    if (role_ == NodeRole::Deputy) {
        host_.notify("Ведущий недоступен: вы становитесь ведущим", false);
        promote(MasterInit::Origin::Failover, std::nullopt);
        return;
    }

    // A NORMAL node can briefly miss the deputy while it is promoting itself.
    // Keep the session alive for a bounded grace period instead of terminating
    // on the first timeout after switching to the deputy endpoint.
    if (provisionalMaster_) {
        if (failoverDeadline_ && s_.clock.now() < *failoverDeadline_) {
            s_.messenger.watch(masterEp_, masterId_);
            try {
                s_.messenger.sendRequest(masterEp_, masterId_, PingMsg{});
            } catch (const ProtocolError&) {
                // The fixed deadline below remains authoritative.
            }
            return;
        }
        host_.finish("Новый ведущий не подтвердил переход: игра завершена", true);
        return;
    }

    const Participant* deputy = model_.findByRole(NodeRole::Deputy);
    if (!deputy || !deputy->endpoint.isSet() || deputy->id == selfId_) {
        host_.finish("Ведущий недоступен, заместитель не найден: игра завершена", true);
        return;
    }

    host_.notify("Ведущий недоступен: ожидаем переход заместителя", false);
    provisionalMaster_ = true;
    failoverDeadline_ = s_.clock.now() + Millis(3 * timing::kPeerTimeoutMs);
    switchMaster(deputy->endpoint, deputy->id);
}

void ReplicaController::onTick() {
    const TimePoint now = s_.clock.now();

    if (leaving_ && now >= leaveDeadline_) {
        host_.finish("Вы вышли из игры", false);
        return;
    }

    if (statusPending_ && statusDeadline_ && now >= *statusDeadline_) {
        statusPending_ = false;
        statusSeq_.reset();
        statusDeadline_.reset();
    }

    if (provisionalMaster_ && failoverDeadline_ && now >= *failoverDeadline_) {
        host_.finish("Новый ведущий не подтвердил переход: игра завершена", true);
        return;
    }

    for (const Endpoint& lost : s_.messenger.lostPeers()) {
        if (lost == masterEp_) {
            masterLost();
            return;
        }
    }
}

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
    statusDeadline_ = s_.clock.now() + Millis(timing::kPeerTimeoutMs);
}

void ReplicaController::leave() {
    if (leaving_) return;
    leaving_ = true;
    leaveSeq_ = s_.messenger.sendRequest(masterEp_, masterId_, LeaveMsg{});
    leaveDeadline_ = s_.clock.now() + Millis(timing::kLeaveGraceMs);
}

void ReplicaController::cheatForceStep() {
    host_.notify("CHEAT: сначала узурпация MASTER…", false);
    cheatUsurpMaster();
}

void ReplicaController::cheatForceFood() {
    host_.notify("CHEAT: сначала узурпация MASTER…", false);
    cheatUsurpMaster();
}

void ReplicaController::cheatUsurpMaster() {
    if (leaving_) return;

    ModelSnapshot snap = model_.snapshot();
    for (auto& p : snap.participants) {
        if (p.id == selfId_) p.role = NodeRole::Master;
        else if (p.role == NodeRole::Master || p.role == NodeRole::Deputy) p.role = NodeRole::Normal;
    }

    MasterInit mi;
    mi.origin = MasterInit::Origin::Cheat;
    mi.snapshot = std::move(snap);
    mi.selfId = selfId_;
    mi.firstOrder = lastOrder_ + 1;

    s_.messenger.unwatch(masterEp_);
    host_.notify("CHEAT: вы MASTER; прежний ведущий остаётся в игре как игрок. F/T доступны", false);
    host_.becomeMaster(std::move(mi));
}

std::optional<SessionView> ReplicaController::view() const {
    SessionView v = buildView(model_, selfId_);
    v.statusRequestPending = statusPending_;
    v.leaving = leaving_;
    return v;
}

} // namespace snakes
