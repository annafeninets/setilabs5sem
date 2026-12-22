#include "session/MasterController.hpp"

#include "core/Utf8.hpp"
#include "model/StateMapper.hpp"

namespace snakes {

using namespace proto;

MasterController::MasterController(SessionServices& services, ISessionHost& host, MasterInit init)
    : s_(services), host_(host), init_(init), model_(GameModel::fromSnapshot(init.snapshot, services.rng)), selfId_(init.selfId) {}

void MasterController::start() {
    s_.messenger.setSelfId(selfId_);
    model_.setRole(selfId_, NodeRole::Master);
    const TimePoint now = s_.clock.now();
    if (init_.origin != MasterInit::Origin::NewGame) {
        // Смена MASTER: удаляем прежнего MASTER и его змейку, участников без адреса — тоже.
        if (init_.removeId) model_.removeParticipant(*init_.removeId);
        std::vector<std::int32_t> unreachable;
        for (const auto& [id, p] : model_.participants())
            if (id != selfId_ && !p.endpoint.isSet()) unreachable.push_back(id);
        for (auto id : unreachable) model_.removeParticipant(id);
        if (init_.firstOrder && model_.stateOrder() < *init_.firstOrder - 1) model_.setStateOrder(*init_.firstOrder - 1);
        for (const auto& [id, p] : model_.participants())
            if (id != selfId_) s_.messenger.watch(p.endpoint, id);
        ensureDeputy();
        publishChange(true);  // NodeRoleChange(sender_role=MASTER) всем + новый StateMsg
    }
    nextTick_ = now + Millis(model_.config().stateDelayMs);
    announce();
}

// ------------------------------------------------------------------ входящие

const Participant* MasterController::authenticate(const Endpoint& from, const GameMessage& m) const {
    if (!m.gameName || *m.gameName != model_.name()) return nullptr;
    const Participant* p = model_.findByEndpoint(from);
    if (!p) return nullptr;
    if (!m.senderId || *m.senderId != p->id) return nullptr;
    if (!m.receiverId || *m.receiverId != selfId_) return nullptr;
    return p;
}

void MasterController::onMessage(const Endpoint& from, const GameMessage& m) {
    if (!m.gameName || *m.gameName != model_.name()) return;  // чужая игра
    if (leavePhase_ != LeavePhase::None) {
        if (m.is<AckMsg>()) handleAck(from, m);
        return;
    }
    const Participant* member = authenticate(from, m);
    if (member) s_.messenger.noteHeard(from);

    if (m.is<AckMsg>()) { if (member) handleAck(from, m); return; }
    if (m.is<JoinMsg>()) { handleJoin(from, m); return; }
    if (!requiresAck(m.body)) return;

    // Дедупликация идёт до проверки членства: повтор Leave после удаления получает прежний ACK.
    if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;
    if (!member) return;  // неверный endpoint/ID: состояние не меняется, окно не продвигается
    Participant copy = *member;  // member может быть удалён внутри обработчика

    if (m.is<PingMsg>()) {
        s_.messenger.ack(from, m.msgSeq, copy.id);
    } else if (m.is<SteerMsg>()) {
        handleSteer(copy, m);
    } else if (m.is<PlayerStatusChangeMsg>()) {
        handleStatusChange(copy, from, m);
    } else if (m.is<LeaveMsg>()) {
        handleLeave(copy, from, m);
    }
    // State, NodeRoleChange, Error от участников MASTER не нужны: без ACK и без эффекта
}

void MasterController::handleAck(const Endpoint& from, const GameMessage& m) {
    auto acked = s_.messenger.onAck(from, m.msgSeq);
    if (!acked || leavePhase_ == LeavePhase::None) return;
    if (from == leaveDeputy_ && acked->msgSeq == leaveSeq_) {
        if (leavePhase_ == LeavePhase::SendingState) {
            // Заместитель получил актуальный State; теперь передаём ему управление.
            NodeRoleChangeMsg nrc;
            nrc.senderRole = NodeRole::Normal;
            nrc.receiverRole = NodeRole::Master;
            nrc.stateOrder = model_.stateOrder() + 1;  // номер следующего состояния нового MASTER
            const Participant* dep = model_.findByEndpoint(from);
            leaveSeq_ = s_.messenger.sendRequest(from, dep ? std::optional<std::int32_t>(dep->id) : std::nullopt, nrc);
            leavePhase_ = LeavePhase::SendingRole;
        } else {
            finishLeave();
        }
    }
}

void MasterController::handleJoin(const Endpoint& from, const GameMessage& m) {
    const JoinMsg& j = m.as<JoinMsg>();
    if (j.gameName != model_.name() || *m.gameName != model_.name()) return;
    if (s_.messenger.admit(from, m.msgSeq) != ReliableMessenger::Admission::Fresh) return;

    // Повторный Join уже подключённого endpoint возвращает существующий ID без новой змейки.
    if (const Participant* existing = model_.findByEndpoint(from)) {
        s_.messenger.ack(from, m.msgSeq, existing->id);
        sendStateTo(*existing);
        return;
    }
    const std::string name = trim(j.playerName);
    if (name.empty() || name.size() > kMaxPlayerNameBytes) {
        s_.messenger.reject(from, m.msgSeq, std::nullopt, "Некорректное имя игрока (1..24 байта UTF-8)");
        return;
    }
    if (!model_.hasFreeParticipantSlot()) {
        s_.messenger.reject(from, m.msgSeq, std::nullopt, "В игре уже 6 участников");
        return;
    }
    auto res = model_.addParticipant(name, from, j.playerType, j.requestedStatus, NodeRole::Normal);
    switch (res.failure) {
        case JoinFailure::None: break;
        case JoinFailure::GameFull:
            s_.messenger.reject(from, m.msgSeq, std::nullopt, "В игре уже 6 участников");
            return;
        case JoinFailure::NoRoomForSnake:
            s_.messenger.reject(from, m.msgSeq, std::nullopt,
                                int(model_.snakes().size()) >= kMaxSnakes ? "В игре уже 4 змейки" : "На поле нет свободного места для змейки");
            return;
        case JoinFailure::IdsExhausted:
            s_.messenger.reject(from, m.msgSeq, std::nullopt, "Исчерпан диапазон идентификаторов игроков");
            return;
    }
    s_.messenger.ack(from, m.msgSeq, res.id);  // ACK с выданным ID, затем состояние
    s_.messenger.watch(from, res.id);
    ensureDeputy();
    publishChange();
}

void MasterController::handleSteer(const Participant& p, const GameMessage& m) {
    std::int64_t& last = lastSteerSeq_[p.id];
    const bool fresh = m.msgSeq > last;
    if (fresh) {
        last = m.msgSeq;
        // Допустимая команда запоминается до расчёта хода; недопустимая не отменяет предыдущую.
        if (p.status == PlayerStatus::Playing) model_.steer(p.id, m.as<SteerMsg>().direction);
    }
    s_.messenger.ack(Endpoint(p.endpoint), m.msgSeq, p.id);  // устаревшая команда подтверждается без применения
}

void MasterController::handleStatusChange(const Participant& p, const Endpoint& from, const GameMessage& m) {
    std::int64_t& last = lastStatusSeq_[p.id];
    if (m.msgSeq < last) {  // запоздавший запрос не отменяет более новый
        s_.messenger.ack(from, m.msgSeq, p.id);
        return;
    }
    last = m.msgSeq;
    switch (model_.changeStatus(p.id, m.as<PlayerStatusChangeMsg>().status)) {
        case StatusChangeResult::Changed:
            s_.messenger.ack(from, m.msgSeq, p.id);
            publishChange();
            break;
        case StatusChangeResult::Unchanged:
            s_.messenger.ack(from, m.msgSeq, p.id);
            if (const Participant* cur = model_.find(p.id)) sendStateTo(*cur);  // актуальный State без роста state_order
            break;
        case StatusChangeResult::NoRoomForSnake:
            s_.messenger.reject(from, m.msgSeq, p.id,
                                int(model_.snakes().size()) >= kMaxSnakes ? "В игре уже 4 змейки" : "На поле нет свободного места для змейки");
            break;
        case StatusChangeResult::UnknownPlayer: break;
    }
}

void MasterController::handleLeave(const Participant& p, const Endpoint& from, const GameMessage& m) {
    s_.messenger.ack(from, m.msgSeq, p.id);
    removeMember(p.id);
}

void MasterController::onDiscover(const Endpoint& from) {
    if (leavePhase_ != LeavePhase::None) return;
    s_.messenger.sendDatagram(from, announcementMsg());
}

// ------------------------------------------------------------------ состояние и рассылка

void MasterController::removeMember(std::int32_t id) {
    const Participant* p = model_.find(id);
    if (!p || id == selfId_) return;
    const Endpoint ep = p->endpoint;
    model_.removeParticipant(id);
    lastSteerSeq_.erase(id);
    s_.messenger.unwatch(ep);  // повторы прекращаются
    if (deputyNotice_ == id) deputyNotice_.reset();
    ensureDeputy();
    publishChange();
}

void MasterController::ensureDeputy() {
    if (model_.findByRole(NodeRole::Deputy)) return;
    for (const auto& [id, p] : model_.participants()) {
        if (p.role == NodeRole::Normal) {  // подходит любой NORMAL, включая наблюдателей
            model_.setRole(id, NodeRole::Deputy);
            deputyNotice_ = id;
            return;
        }
    }
}

void MasterController::publishChange(bool announceMastership) {
    if (!model_.advanceOrder()) {
        host_.finish("Исчерпан диапазон state_order: игра завершена", true);
        return;
    }
    const std::int32_t order = model_.stateOrder();
    for (const auto& [id, p] : model_.participants()) {
        if (id == selfId_) continue;
        const bool isNewDeputy = deputyNotice_ && *deputyNotice_ == id;
        if (!announceMastership && !isNewDeputy) continue;
        NodeRoleChangeMsg nrc;
        if (announceMastership) nrc.senderRole = NodeRole::Master;
        if (isNewDeputy) nrc.receiverRole = NodeRole::Deputy;
        nrc.stateOrder = order;
        s_.messenger.sendRequest(p.endpoint, id, nrc);
    }
    deputyNotice_.reset();
    broadcastState();
}

void MasterController::broadcastState() {
    StateMsg msg{StateMapper::toDto(model_.snapshot(), selfId_)};
    for (const auto& [id, p] : model_.participants())
        if (id != selfId_) s_.messenger.sendRequest(p.endpoint, id, msg);
}

void MasterController::sendStateTo(const Participant& p) {
    s_.messenger.sendRequest(p.endpoint, p.id, StateMsg{StateMapper::toDto(model_.snapshot(), selfId_)});
}

void MasterController::doStep() {
    auto died = model_.step();
    for (auto id : died)
        if (id == selfId_) host_.notify("Ваша змейка погибла. Вы наблюдаете; можно вернуться к игре.", false);
    publishChange();
}

AnnouncementMsg MasterController::announcementMsg() const {
    AnnouncementMsg a;
    a.games.push_back(StateMapper::announcement(model_));
    return a;
}

void MasterController::announce() {
    lastAnnounce_ = s_.clock.now();
    s_.messenger.multicast(announcementMsg());
    if (inviteServer_) {
        if (auto server = s_.courseServer()) s_.messenger.sendDatagram(*server, announcementMsg());
    }
}

void MasterController::onTick() {
    const TimePoint now = s_.clock.now();
    if (leavePhase_ != LeavePhase::None) {
        if (now >= leaveDeadline_) finishLeave();  // связь неисправна: выходим, дальше обычный failover
        return;
    }
    for (const Endpoint& lost : s_.messenger.lostPeers()) {
        const Participant* p = model_.findByEndpoint(lost);
        if (p) removeMember(p->id);
        else s_.messenger.unwatch(lost);
    }
    const Millis delay(model_.config().stateDelayMs);
    int guard = 0;
    while (now >= nextTick_ && guard++ < 4) {
        doStep();
        nextTick_ += delay;  // изменения между ходами расписание не сдвигают
    }
    if (now >= nextTick_) nextTick_ = now + delay;  // сильное отставание (например, пауза процесса)
    if (!lastAnnounce_ || now - *lastAnnounce_ >= Millis(1000)) announce();
}

// ------------------------------------------------------------------ команды пользователя

void MasterController::steer(Direction d) {
    if (leavePhase_ != LeavePhase::None) return;
    model_.steer(selfId_, d);
}

void MasterController::requestStatus(PlayerStatus st) {
    if (leavePhase_ != LeavePhase::None) return;
    switch (model_.changeStatus(selfId_, st)) {
        case StatusChangeResult::Changed: publishChange(); break;
        case StatusChangeResult::NoRoomForSnake:
            host_.notify(int(model_.snakes().size()) >= kMaxSnakes ? "В игре уже 4 змейки: вернуться нельзя"
                                                                   : "На поле нет свободного места для змейки",
                         true);
            break;
        default: break;
    }
}

void MasterController::toggleRobotInvite() {
    inviteServer_ = !inviteServer_;
    host_.notify(inviteServer_ ? "Игра отправляется серверу курса: ждите робота" : "Приглашение робота отключено", false);
    if (inviteServer_) announce();
}

void MasterController::leave() {
    if (leavePhase_ != LeavePhase::None) return;
    const Participant* dep = model_.findByRole(NodeRole::Deputy);
    if (!dep) {
        finishLeave();
        return;
    }
    // Сначала передаём DEPUTY актуальный State и ждём ACK, затем NodeRoleChange(NORMAL -> MASTER).
    leaveDeputy_ = dep->endpoint;
    leaveSeq_ = s_.messenger.sendRequest(dep->endpoint, dep->id, StateMsg{StateMapper::toDto(model_.snapshot(), selfId_)});
    leavePhase_ = LeavePhase::SendingState;
    leaveDeadline_ = s_.clock.now() + Millis(1000);
}

void MasterController::finishLeave() { host_.finish("Вы вышли из игры", false); }

std::optional<SessionView> MasterController::view() const {
    SessionView v = buildView(model_, selfId_);
    v.leaving = leavePhase_ != LeavePhase::None;
    v.inviteRobotActive = inviteServer_;
    v.canInviteRobot = true;
    return v;
}

}  // namespace snakes
