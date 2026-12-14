#include "net/ReliableMessenger.hpp"

#include <algorithm>
#include <limits>

#include "core/Utf8.hpp"

namespace snakes {

using namespace proto;

ReliableMessenger::ReliableMessenger(ITransport& transport, const IClock& clock, MessengerParams params)
    : transport_(transport), clock_(clock), params_(params) {}

void ReliableMessenger::beginSession(std::string gameName) {
    endSession();
    gameName_ = std::move(gameName);
}

void ReliableMessenger::endSession() {
    pending_.clear();
    peers_.clear();
    windows_.clear();
    selfId_.reset();
    gameName_.clear();
}

std::int64_t ReliableMessenger::allocSeq() {
    if (nextSeq_ == std::numeric_limits<std::int64_t>::max())
        throw ProtocolError("исчерпан счётчик msg_seq: необходимо выйти из игры");
    return nextSeq_++;
}

std::string ReliableMessenger::encodeChecked(const GameMessage& m) const {
    std::string bytes = Codec::encode(m);
    const std::size_t limit = transport_.maxDatagramBytes();
    if (bytes.size() > limit) {
        throw ProtocolError(
            "сообщение " + std::to_string(bytes.size()) + " байт не влезает в MTU "
            + std::to_string(transport_.pathMtu()) + " (макс. UDP payload "
            + std::to_string(limit) + " байт). При малом MTU у MASTER State не уходит.");
    }
    return bytes;
}

void ReliableMessenger::transmit(const Endpoint& to, const std::string& bytes) {
    transport_.sendTo(to, bytes);
    auto it = peers_.find(to);
    if (it != peers_.end()) it->second.lastSent = clock_.now();
}

std::int64_t ReliableMessenger::sendRequest(const Endpoint& to, std::optional<std::int32_t> receiverId,
                                            MessageBody body) {
    GameMessage m;
    m.msgSeq = allocSeq();
    m.senderId = selfId_;
    m.receiverId = receiverId;
    m.gameName = gameName_;
    m.body = std::move(body);

    auto& queue = pending_[to];
    const bool replaceable = m.is<SteerMsg>() || m.is<StateMsg>();
    const bool droppable = replaceable || m.is<PingMsg>();
    if (replaceable) {
        for (auto it = queue.begin(); it != queue.end();) {
            bool same = (m.is<SteerMsg>() && it->second.msg.is<SteerMsg>()) ||
                        (m.is<StateMsg>() && it->second.msg.is<StateMsg>());
            it = same ? queue.erase(it) : std::next(it);
        }
    }
    if (droppable && queue.size() >= params_.maxPendingPerPeer) {
        for (auto it = queue.begin(); it != queue.end(); ++it) {
            if (it->second.msg.is<PingMsg>() || it->second.msg.is<SteerMsg>() || it->second.msg.is<StateMsg>()) {
                queue.erase(it);
                break;
            }
        }
        if (queue.size() >= params_.maxPendingPerPeer) return m.msgSeq;  // нечего вытеснять: сообщение пропускаем
    }
    while (!queue.empty() && queue.begin()->first <= m.msgSeq - std::int64_t(params_.dedupWindow))
        queue.erase(queue.begin());

    Pending p;
    p.bytes = encodeChecked(m);
    p.msg = std::move(m);
    p.firstSent = p.lastSent = clock_.now();
    const std::int64_t seq = p.msg.msgSeq;
    transmit(to, p.bytes);
    queue.emplace(seq, std::move(p));
    return seq;
}

void ReliableMessenger::sendDatagram(const Endpoint& to, MessageBody body) {
    GameMessage m;
    m.msgSeq = allocSeq();
    m.body = std::move(body);
    transmit(to, encodeChecked(m));
}

void ReliableMessenger::multicast(MessageBody body) {
    GameMessage m;
    m.msgSeq = allocSeq();
    m.body = std::move(body);
    transport_.sendMulticast(encodeChecked(m));
}

ReliableMessenger::Admission ReliableMessenger::admit(const Endpoint& from, std::int64_t seq) {
    auto it = windows_.find(from);
    if (it == windows_.end()) {
        return windows_.size() >= params_.maxTrackedPeers ? Admission::Dropped : Admission::Fresh;
    }
    Window& w = it->second;
    if (seq <= w.high - std::int64_t(params_.dedupWindow)) return Admission::Dropped;
    auto r = w.replies.find(seq);
    if (r != w.replies.end()) {
        transmit(from, r->second);
        return Admission::Replayed;
    }
    return Admission::Fresh;
}

bool ReliableMessenger::commit(const Endpoint& from, std::int64_t seq, std::string reply) {
    auto it = windows_.find(from);
    if (it == windows_.end()) {
        if (windows_.size() >= params_.maxTrackedPeers) return false;
        it = windows_.emplace(from, Window{}).first;
    }
    Window& w = it->second;
    w.replies[seq] = std::move(reply);
    if (seq > w.high) {
        w.high = seq;
        const std::int64_t low = w.high - std::int64_t(params_.dedupWindow) + 1;
        for (auto r = w.replies.begin(); r != w.replies.end();) r = (r->first < low) ? w.replies.erase(r) : std::next(r);
    }
    return true;
}

void ReliableMessenger::ack(const Endpoint& from, std::int64_t seq, std::optional<std::int32_t> receiverId) {
    GameMessage m;
    m.msgSeq = seq;
    m.senderId = selfId_;
    m.receiverId = receiverId;
    m.gameName = gameName_;
    m.body = AckMsg{};
    std::string bytes = encodeChecked(m);
    commit(from, seq, bytes);
    transmit(from, bytes);
}

void ReliableMessenger::reject(const Endpoint& from, std::int64_t requestSeq, std::optional<std::int32_t> receiverId,
                               const std::string& text) {
    ErrorMsg e;
    e.message = truncateUtf8(text, kMaxErrorBytes);
    e.requestSeq = requestSeq;
    GameMessage m;
    m.msgSeq = allocSeq();
    m.senderId = selfId_;
    m.receiverId = receiverId;
    m.gameName = gameName_;
    m.body = e;
    std::string bytes = encodeChecked(m);
    commit(from, requestSeq, bytes);
    Pending p;
    p.bytes = bytes;
    p.msg = m;
    p.firstSent = p.lastSent = clock_.now();
    transmit(from, bytes);
    pending_[from].emplace(m.msgSeq, std::move(p));
}

std::optional<GameMessage> ReliableMessenger::onAck(const Endpoint& from, std::int64_t seq) {
    auto q = pending_.find(from);
    if (q == pending_.end()) return std::nullopt;
    auto it = q->second.find(seq);
    if (it == q->second.end()) return std::nullopt;
    GameMessage m = std::move(it->second.msg);
    q->second.erase(it);
    if (q->second.empty()) pending_.erase(q);
    return m;
}

void ReliableMessenger::watch(const Endpoint& ep, std::optional<std::int32_t> receiverId) {
    const TimePoint now = clock_.now();
    peers_[ep] = Peer{receiverId, now, now};
}

void ReliableMessenger::unwatch(const Endpoint& ep) {
    peers_.erase(ep);
    pending_.erase(ep);
}

void ReliableMessenger::setPeerReceiverId(const Endpoint& ep, std::optional<std::int32_t> id) {
    auto it = peers_.find(ep);
    if (it != peers_.end()) it->second.receiverId = id;
}

void ReliableMessenger::noteHeard(const Endpoint& ep) {
    auto it = peers_.find(ep);
    if (it != peers_.end()) it->second.lastHeard = clock_.now();
}

std::vector<Endpoint> ReliableMessenger::lostPeers() const {
    std::vector<Endpoint> lost;
    const TimePoint now = clock_.now();
    for (const auto& [ep, p] : peers_)
        if (now - p.lastHeard >= params_.peerTimeout) lost.push_back(ep);
    return lost;
}

void ReliableMessenger::retarget(const Endpoint& from, const Endpoint& to, std::optional<std::int32_t> newReceiverId) {
    auto q = pending_.find(from);
    if (q == pending_.end() || from == to) return;
    auto moved = std::move(q->second);
    pending_.erase(q);
    auto& dest = pending_[to];
    for (auto& [seq, p] : moved) {
        if (p.msg.is<PingMsg>()) continue;
        p.msg.receiverId = newReceiverId;
        p.bytes = encodeChecked(p.msg);
        p.lastSent = clock_.now();
        transmit(to, p.bytes);
        dest.emplace(seq, std::move(p));
    }
}

bool ReliableMessenger::hasPending(const Endpoint& ep, std::int64_t seq) const {
    auto q = pending_.find(ep);
    return q != pending_.end() && q->second.count(seq) > 0;
}

std::size_t ReliableMessenger::pendingCount(const Endpoint& ep) const {
    auto q = pending_.find(ep);
    return q == pending_.end() ? 0 : q->second.size();
}

std::size_t ReliableMessenger::pendingTotal() const {
    std::size_t n = 0;
    for (const auto& [ep, q] : pending_) n += q.size();
    return n;
}

void ReliableMessenger::tick() {
    const TimePoint now = clock_.now();
    for (auto q = pending_.begin(); q != pending_.end();) {
        const bool watched = peers_.count(q->first) > 0;
        for (auto it = q->second.begin(); it != q->second.end();) {
            Pending& p = it->second;
            if (!watched && !p.msg.is<JoinMsg>() && now - p.firstSent >= params_.peerTimeout) {
                it = q->second.erase(it);
                continue;
            }
            if (now - p.lastSent >= params_.retransmit) {
                p.lastSent = now;
                transmit(q->first, p.bytes);
            }
            ++it;
        }
        q = q->second.empty() ? pending_.erase(q) : std::next(q);
    }
    std::vector<std::pair<Endpoint, std::optional<std::int32_t>>> idle;
    for (const auto& [ep, p] : peers_)
        if (now - p.lastSent >= params_.pingIdle) idle.emplace_back(ep, p.receiverId);
    for (const auto& [ep, rid] : idle) sendRequest(ep, rid, PingMsg{});
}

}