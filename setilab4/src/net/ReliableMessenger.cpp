#include "net/ReliableMessenger.hpp"

#include <algorithm>
#include <limits>

#include "core/Utf8.hpp"

namespace snakes {

using namespace proto;

namespace {
bool isDroppable(const GameMessage& m) {
    return m.is<SteerMsg>() || m.is<StateMsg>() || m.is<PingMsg>();
}
bool isReplaceable(const GameMessage& m) {
    return m.is<SteerMsg>() || m.is<StateMsg>();
}
}  // namespace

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

void ReliableMessenger::purgeOutOfWindowDroppable(std::map<std::int64_t, Pending>& queue, std::int64_t newestSeq) {
    const std::int64_t low = newestSeq - std::int64_t(params_.dedupWindow);
    for (auto it = queue.begin(); it != queue.end();) {
        if (it->first > low) break;
        if (isDroppable(it->second.msg)) it = queue.erase(it);
        else ++it;
    }
}

std::int64_t ReliableMessenger::sendRequest(const Endpoint& to, std::optional<std::int32_t> receiverId,
                                            MessageBody body) {
    GameMessage m;
    m.senderId = selfId_;
    m.receiverId = receiverId;
    m.gameName = gameName_;
    m.body = std::move(body);

    auto& queue = pending_[to];
    if (isReplaceable(m)) {
        for (auto it = queue.begin(); it != queue.end();) {
            bool same = (m.is<SteerMsg>() && it->second.msg.is<SteerMsg>()) ||
                        (m.is<StateMsg>() && it->second.msg.is<StateMsg>());
            it = same ? queue.erase(it) : std::next(it);
        }
    }

    const bool droppable = isDroppable(m);
    if (queue.size() >= params_.maxPendingPerPeer) {
        if (droppable) {
            for (auto it = queue.begin(); it != queue.end(); ++it) {
                if (isDroppable(it->second.msg)) {
                    queue.erase(it);
                    break;
                }
            }
        }
        if (queue.size() >= params_.maxPendingPerPeer) {
            if (droppable) {
                for (auto it = queue.begin(); it != queue.end(); ++it) {
                    if (isDroppable(it->second.msg)) {
                        queue.erase(it);
                        break;
                    }
                }
            }
        }
        if (queue.size() >= params_.maxPendingPerPeer) {
            throw ProtocolError("очередь неподтверждённых сообщений к endpoint переполнена (лимит "
                               + std::to_string(params_.maxPendingPerPeer) + ")");
        }
    }

    m.msgSeq = allocSeq();
    purgeOutOfWindowDroppable(queue, m.msgSeq);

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
    const bool advance =
        seq > w.high && (w.high < 0 || seq <= w.high + std::int64_t(params_.dedupWindow));
    if (advance) {
        w.high = seq;
        const std::int64_t low = w.high - std::int64_t(params_.dedupWindow) + 1;
        for (auto r = w.replies.begin(); r != w.replies.end();)
            r = (r->first < low) ? w.replies.erase(r) : std::next(r);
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
    transmit(from, bytes);

    auto& queue = pending_[from];
    purgeOutOfWindowDroppable(queue, m.msgSeq);
    if (queue.size() >= params_.maxPendingPerPeer) {
        for (auto it = queue.begin(); it != queue.end(); ++it) {
            if (isDroppable(it->second.msg)) {
                queue.erase(it);
                break;
            }
        }
    }
    if (queue.size() >= params_.maxPendingPerPeer) return;

    Pending p;
    p.bytes = bytes;
    p.msg = std::move(m);
    p.firstSent = p.lastSent = clock_.now();
    queue.emplace(p.msg.msgSeq, std::move(p));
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
}

void ReliableMessenger::dropPending(const Endpoint& ep) {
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
        if (dest.size() >= params_.maxPendingPerPeer) {
            bool freed = false;
            for (auto it = dest.begin(); it != dest.end(); ++it) {
                if (isDroppable(it->second.msg)) {
                    dest.erase(it);
                    freed = true;
                    break;
                }
            }
            if (!freed && isDroppable(p.msg)) continue;
            if (!freed) continue;
        }
        if (dest.size() >= params_.maxPendingPerPeer) continue;
        p.msg.receiverId = newReceiverId;
        p.bytes = encodeChecked(p.msg);
        p.lastSent = clock_.now();
        transmit(to, p.bytes);
        dest[seq] = std::move(p);
    }
    if (dest.empty()) pending_.erase(to);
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
    for (const auto& [ep, rid] : idle) {
        try {
            sendRequest(ep, rid, PingMsg{});
        } catch (const ProtocolError&) {
        }
    }
}

}