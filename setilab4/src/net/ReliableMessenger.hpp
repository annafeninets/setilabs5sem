#pragma once
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/Clock.hpp"
#include "core/Types.hpp"
#include "net/ITransport.hpp"
#include "proto/Codec.hpp"

namespace snakes {

class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct MessengerParams {
    Millis retransmit{timing::kRetransmitMs};
    Millis pingIdle{timing::kPingIdleMs};
    Millis peerTimeout{timing::kPeerTimeoutMs};
    std::size_t dedupWindow = timing::kDedupWindow;
    std::size_t maxPendingPerPeer = timing::kMaxPendingPerPeer;
    std::size_t maxTrackedPeers = timing::kMaxTrackedPeers;
};

class ReliableMessenger {
public:
    ReliableMessenger(ITransport& transport, const IClock& clock, MessengerParams params = {});

    void beginSession(std::string gameName);
    void endSession();
    const std::string& gameName() const { return gameName_; }
    void setSelfId(std::optional<std::int32_t> id) { selfId_ = id; }
    std::optional<std::int32_t> selfId() const { return selfId_; }

    std::int64_t sendRequest(const Endpoint& to, std::optional<std::int32_t> receiverId, proto::MessageBody body);
    void sendDatagram(const Endpoint& to, proto::MessageBody body);
    void multicast(proto::MessageBody body);

    enum class Admission { Fresh, Replayed, Dropped };
    Admission admit(const Endpoint& from, std::int64_t seq);
    void ack(const Endpoint& from, std::int64_t seq, std::optional<std::int32_t> receiverId);
    void reject(const Endpoint& from, std::int64_t requestSeq, std::optional<std::int32_t> receiverId,
                const std::string& text);

    std::optional<proto::GameMessage> onAck(const Endpoint& from, std::int64_t seq);

    void watch(const Endpoint& ep, std::optional<std::int32_t> receiverId);
    void unwatch(const Endpoint& ep);
    void dropPending(const Endpoint& ep);
    bool isWatched(const Endpoint& ep) const { return peers_.count(ep) > 0; }
    void setPeerReceiverId(const Endpoint& ep, std::optional<std::int32_t> id);
    void noteHeard(const Endpoint& ep);
    std::vector<Endpoint> lostPeers() const;
    void retarget(const Endpoint& from, const Endpoint& to, std::optional<std::int32_t> newReceiverId);
    bool hasPending(const Endpoint& ep, std::int64_t seq) const;
    std::size_t pendingCount(const Endpoint& ep) const;
    std::size_t pendingTotal() const;

    void tick();

private:
    struct Pending {
        proto::GameMessage msg;
        std::string bytes;
        TimePoint firstSent;
        TimePoint lastSent;
    };
    struct Peer {
        std::optional<std::int32_t> receiverId;
        TimePoint lastHeard;
        TimePoint lastSent;
    };
    struct Window {
        std::int64_t high = -1;
        std::unordered_map<std::int64_t, std::string> replies;
    };

    std::int64_t allocSeq();
    void transmit(const Endpoint& to, const std::string& bytes);
    std::string encodeChecked(const proto::GameMessage& m) const;
    bool commit(const Endpoint& from, std::int64_t seq, std::string reply);
    void purgeOutOfWindowDroppable(std::map<std::int64_t, Pending>& queue, std::int64_t newestSeq);

    ITransport& transport_;
    const IClock& clock_;
    MessengerParams params_;
    std::string gameName_;
    std::optional<std::int32_t> selfId_;
    std::int64_t nextSeq_ = 0;
    std::map<Endpoint, std::map<std::int64_t, Pending>> pending_;
    std::map<Endpoint, Peer> peers_;
    std::map<Endpoint, Window> windows_;
};
}
