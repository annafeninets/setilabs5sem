#pragma once
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/Clock.hpp"
#include "net/ITransport.hpp"
#include "proto/Codec.hpp"

namespace snakes {

class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct MessengerParams {
    Millis retransmit{100};
    Millis pingIdle{100};
    Millis peerTimeout{1000};
    std::size_t dedupWindow = 1024;
    std::size_t maxPendingPerPeer = 64;
    std::size_t maxTrackedPeers = 64;  // бюджет окон дедупликации (число endpoint)
};

class ReliableMessenger {
public:
    ReliableMessenger(ITransport& transport, const IClock& clock, MessengerParams params = {});

    // Новая игровая сессия: сбрасывает всё, кроме счётчика msg_seq (он ведётся всю жизнь участника).
    void beginSession(std::string gameName);
    void endSession();
    const std::string& gameName() const { return gameName_; }
    void setSelfId(std::optional<std::int32_t> id) { selfId_ = id; }
    std::optional<std::int32_t> selfId() const { return selfId_; }

    // ---- исходящие ----
    // Сообщение, требующее ACK. Повторяется, пока не придёт ACK, не пропадёт сосед или не выйдет из окна.
    std::int64_t sendRequest(const Endpoint& to, std::optional<std::int32_t> receiverId, proto::MessageBody body);
    // Сообщения без подтверждения (Announcement, Discover): без game_name и sender_id в оболочке.
    void sendDatagram(const Endpoint& to, proto::MessageBody body);
    void multicast(proto::MessageBody body);

    // ---- входящие запросы (дедупликация) ----
    enum class Admission { Fresh, Replayed, Dropped };
    // Fresh: сообщение новое, его нужно обработать и затем вызвать ack()/reject() (иначе оно «не принято»).
    // Replayed: повтор; сохранённый ответ уже отправлен. Dropped: ниже окна или нет бюджета — игнорировать.
    Admission admit(const Endpoint& from, std::int64_t seq);
    void ack(const Endpoint& from, std::int64_t seq, std::optional<std::int32_t> receiverId);
    // Отказ: ErrorMsg с request_seq исходного запроса и новым msg_seq (вместо ACK).
    void reject(const Endpoint& from, std::int64_t requestSeq, std::optional<std::int32_t> receiverId,
                const std::string& text);

    // ---- входящий ACK ----
    // Сопоставляет ACK с неподтверждённым сообщением к этому endpoint. Несопоставленный ACK игнорируется.
    std::optional<proto::GameMessage> onAck(const Endpoint& from, std::int64_t seq);

    // ---- связь с соседями ----
    void watch(const Endpoint& ep, std::optional<std::int32_t> receiverId);
    void unwatch(const Endpoint& ep);  // прекращает слежение; pending сохраняются до timeout/dropPending
    void dropPending(const Endpoint& ep);
    bool isWatched(const Endpoint& ep) const { return peers_.count(ep) > 0; }
    void setPeerReceiverId(const Endpoint& ep, std::optional<std::int32_t> id);
    void noteHeard(const Endpoint& ep);
    std::vector<Endpoint> lostPeers() const;
    // Перенос неподтверждённых запросов на другой endpoint (смена MASTER): номер и содержимое сохраняются.
    void retarget(const Endpoint& from, const Endpoint& to, std::optional<std::int32_t> newReceiverId);
    bool hasPending(const Endpoint& ep, std::int64_t seq) const;
    std::size_t pendingCount(const Endpoint& ep) const;
    std::size_t pendingTotal() const;

    // Повторы и Ping. Вызывать часто (интервал меньше 100 мс).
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

}  // namespace snakes