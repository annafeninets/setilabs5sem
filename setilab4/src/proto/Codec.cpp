#include "proto/Codec.hpp"

#include "core/Utf8.hpp"
#include "proto/Wire.hpp"

namespace snakes::proto {
namespace {

using wire::Field;
using wire::Reader;
using wire::Writer;


Writer encodeCoord(const Coord& c) {
    Writer w;
    if (c.x != 0) w.sint32(1, c.x);
    if (c.y != 0) w.sint32(2, c.y);
    return w;
}

Writer encodePlayer(const GamePlayerDto& p) {
    Writer w;
    w.string(1, p.name);
    w.int32(2, p.id);
    if (p.ipAddress) w.string(3, *p.ipAddress);
    if (p.port) w.int32(4, *p.port);
    w.int32(5, static_cast<int>(p.role));
    w.int32(6, static_cast<int>(p.type));
    w.int32(7, p.score);
    w.int32(8, static_cast<int>(p.status));
    return w;
}

Writer encodePlayers(const std::vector<GamePlayerDto>& ps) {
    Writer w;
    for (const auto& p : ps) w.message(1, encodePlayer(p));
    return w;
}

Writer encodeConfig(const GameConfig& c) {
    Writer w;
    w.int32(1, c.width);
    w.int32(2, c.height);
    w.int32(3, c.foodStatic);
    w.int32(5, c.stateDelayMs);
    return w;
}

Writer encodeSnake(const SnakeDto& s) {
    Writer w;
    w.int32(1, s.playerId);
    for (const auto& p : s.points) w.message(2, encodeCoord(p));
    w.int32(4, static_cast<int>(s.headDirection));
    return w;
}

Writer encodeState(const GameStateDto& s) {
    Writer w;
    w.int32(1, s.stateOrder);
    for (const auto& sn : s.snakes) w.message(2, encodeSnake(sn));
    for (const auto& f : s.foods) w.message(3, encodeCoord(f));
    w.message(4, encodePlayers(s.players));
    w.int32(5, s.nextPlayerId);
    return w;
}

Writer encodeAnnouncement(const GameAnnouncementDto& a) {
    Writer w;
    w.message(1, encodePlayers(a.players));
    w.message(2, encodeConfig(a.config));
    w.boolean(3, a.canJoin);
    w.string(4, a.gameName);
    return w;
}

bool toEnumRole(std::uint64_t v, NodeRole& out) {
    if (v > 2) return false;
    out = static_cast<NodeRole>(v);
    return true;
}
bool toEnumStatus(std::uint64_t v, PlayerStatus& out) {
    if (v > 1) return false;
    out = static_cast<PlayerStatus>(v);
    return true;
}
bool toEnumType(std::uint64_t v, PlayerType& out) {
    if (v > 1) return false;
    out = static_cast<PlayerType>(v);
    return true;
}
bool toEnumDir(std::uint64_t v, Direction& out) {
    if (v < 1 || v > 4) return false;
    out = static_cast<Direction>(v);
    return true;
}
bool readString(const Field& f, std::string& out) {
    if (f.type != wire::kLengthDelimited) return false;
    out.assign(f.bytes.data(), f.bytes.size());
    return isValidUtf8(out);
}
std::int32_t asInt32(const Field& f) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(f.varint)); }

bool decodeCoord(std::string_view d, Coord& c) {
    Reader r(d);
    Field f;
    c = Coord{};
    while (r.next(f)) {
        if (f.number == 1 && f.type == wire::kVarint) c.x = wire::zigzagDecode32(f.varint);
        else if (f.number == 2 && f.type == wire::kVarint) c.y = wire::zigzagDecode32(f.varint);
        else if ((f.number == 1 || f.number == 2)) return false;
    }
    return r.ok();
}

bool decodePlayer(std::string_view d, GamePlayerDto& p) {
    Reader r(d);
    Field f;
    p = GamePlayerDto{};
    bool hasName = false, hasId = false, hasRole = false, hasScore = false, hasStatus = false;
    while (r.next(f)) {
        switch (f.number) {
            case 1: if (!readString(f, p.name)) return false; hasName = true; break;
            case 2: if (f.type != wire::kVarint) return false; p.id = asInt32(f); hasId = true; break;
            case 3: { std::string s; if (!readString(f, s)) return false; p.ipAddress = s; break; }
            case 4: if (f.type != wire::kVarint) return false; p.port = asInt32(f); break;
            case 5: if (f.type != wire::kVarint || !toEnumRole(f.varint, p.role)) return false; hasRole = true; break;
            case 6: if (f.type != wire::kVarint || !toEnumType(f.varint, p.type)) return false; break;
            case 7: if (f.type != wire::kVarint) return false; p.score = asInt32(f); hasScore = true; break;
            case 8: if (f.type != wire::kVarint || !toEnumStatus(f.varint, p.status)) return false; hasStatus = true; break;
            default: break;
        }
    }
    return r.ok() && hasName && hasId && hasRole && hasScore && hasStatus;
}

bool decodePlayers(std::string_view d, std::vector<GamePlayerDto>& out) {
    Reader r(d);
    Field f;
    out.clear();
    while (r.next(f)) {
        if (f.number == 1) {
            if (f.type != wire::kLengthDelimited) return false;
            GamePlayerDto p;
            if (!decodePlayer(f.bytes, p)) return false;
            out.push_back(std::move(p));
        }
    }
    return r.ok();
}

bool decodeConfig(std::string_view d, GameConfig& c) {
    Reader r(d);
    Field f;
    c = GameConfig{};
    while (r.next(f)) {
        if (f.type != wire::kVarint) { if (f.number == 1 || f.number == 2 || f.number == 3 || f.number == 5) return false; continue; }
        switch (f.number) {
            case 1: c.width = asInt32(f); break;
            case 2: c.height = asInt32(f); break;
            case 3: c.foodStatic = asInt32(f); break;
            case 5: c.stateDelayMs = asInt32(f); break;
            default: break;
        }
    }
    return r.ok();
}

bool decodeSnake(std::string_view d, SnakeDto& s) {
    Reader r(d);
    Field f;
    s = SnakeDto{};
    bool hasId = false, hasDir = false;
    while (r.next(f)) {
        switch (f.number) {
            case 1: if (f.type != wire::kVarint) return false; s.playerId = asInt32(f); hasId = true; break;
            case 2: {
                if (f.type != wire::kLengthDelimited) return false;
                Coord c;
                if (!decodeCoord(f.bytes, c)) return false;
                s.points.push_back(c);
                break;
            }
            case 4: if (f.type != wire::kVarint || !toEnumDir(f.varint, s.headDirection)) return false; hasDir = true; break;
            default: break;
        }
    }
    return r.ok() && hasId && hasDir;
}

bool decodeState(std::string_view d, GameStateDto& s) {
    Reader r(d);
    Field f;
    s = GameStateDto{};
    bool hasOrder = false, hasPlayers = false, hasNext = false;
    while (r.next(f)) {
        switch (f.number) {
            case 1: if (f.type != wire::kVarint) return false; s.stateOrder = asInt32(f); hasOrder = true; break;
            case 2: {
                if (f.type != wire::kLengthDelimited) return false;
                SnakeDto sn;
                if (!decodeSnake(f.bytes, sn)) return false;
                s.snakes.push_back(std::move(sn));
                break;
            }
            case 3: {
                if (f.type != wire::kLengthDelimited) return false;
                Coord c;
                if (!decodeCoord(f.bytes, c)) return false;
                s.foods.push_back(c);
                break;
            }
            case 4:
                if (f.type != wire::kLengthDelimited || !decodePlayers(f.bytes, s.players)) return false;
                hasPlayers = true;
                break;
            case 5: if (f.type != wire::kVarint) return false; s.nextPlayerId = asInt32(f); hasNext = true; break;
            default: break;
        }
    }
    return r.ok() && hasOrder && hasPlayers && hasNext;
}

bool decodeAnnouncement(std::string_view d, GameAnnouncementDto& a) {
    Reader r(d);
    Field f;
    a = GameAnnouncementDto{};
    bool hasPlayers = false, hasConfig = false, hasName = false;
    while (r.next(f)) {
        switch (f.number) {
            case 1:
                if (f.type != wire::kLengthDelimited || !decodePlayers(f.bytes, a.players)) return false;
                hasPlayers = true;
                break;
            case 2:
                if (f.type != wire::kLengthDelimited || !decodeConfig(f.bytes, a.config)) return false;
                hasConfig = true;
                break;
            case 3: if (f.type != wire::kVarint) return false; a.canJoin = f.varint != 0; break;
            case 4: if (!readString(f, a.gameName)) return false; hasName = true; break;
            default: break;
        }
    }
    return r.ok() && hasPlayers && hasConfig && hasName;
}

}
std::string Codec::encode(const GameMessage& m) {
    Writer w;
    w.int64(1, m.msgSeq);
    struct Visitor {
        int field = 0;
        Writer payload;
        void operator()(const PingMsg&) { field = 2; }
        void operator()(const SteerMsg& m) { field = 3; payload.int32(1, static_cast<int>(m.direction)); }
        void operator()(const AckMsg&) { field = 4; }
        void operator()(const StateMsg& m) { field = 5; payload.message(1, encodeState(m.state)); }
        void operator()(const AnnouncementMsg& m) {
            field = 6;
            for (const auto& g : m.games) payload.message(1, encodeAnnouncement(g));
        }
        void operator()(const JoinMsg& m) {
            field = 7;
            if (m.playerType != PlayerType::Human) payload.int32(1, static_cast<int>(m.playerType));
            payload.string(3, m.playerName);
            payload.string(4, m.gameName);
            payload.int32(6, static_cast<int>(m.requestedStatus));
        }
        void operator()(const ErrorMsg& m) {
            field = 8;
            payload.string(1, m.message);
            payload.int64(2, m.requestSeq);
        }
        void operator()(const NodeRoleChangeMsg& m) {
            field = 9;
            if (m.senderRole) payload.int32(1, static_cast<int>(*m.senderRole));
            if (m.receiverRole) payload.int32(2, static_cast<int>(*m.receiverRole));
            payload.int32(3, m.stateOrder);
        }
        void operator()(const DiscoverMsg&) { field = 12; }
        void operator()(const PlayerStatusChangeMsg& m) { field = 15; payload.int32(1, static_cast<int>(m.status)); }
        void operator()(const LeaveMsg&) { field = 16; }
    } v;
    std::visit(v, m.body);
    if (v.field >= 2 && v.field <= 9) w.message(v.field, v.payload);
    if (m.senderId) w.int32(10, *m.senderId);
    if (m.receiverId) w.int32(11, *m.receiverId);
    if (v.field == 12) w.message(12, v.payload);
    w.uint32(13, static_cast<std::uint32_t>(kProtocolVersion));
    if (v.field == 15) w.message(15, v.payload);
    if (v.field == 16) w.message(16, v.payload);
    if (m.gameName) w.string(17, *m.gameName);
    return w.take();
}

std::optional<GameMessage> Codec::decode(std::string_view datagram) {
    if (datagram.empty() || datagram.size() > kMaxDatagramBytes) return std::nullopt;
    Reader r(datagram);
    Field f;
    GameMessage m;
    bool hasSeq = false, hasVersion = false, hasBody = false;
    while (r.next(f)) {
        auto setBody = [&](MessageBody b) -> bool {
            if (hasBody) return false;
            m.body = std::move(b);
            hasBody = true;
            return true;
        };
        switch (f.number) {
            case 1: if (f.type != wire::kVarint) return std::nullopt; m.msgSeq = static_cast<std::int64_t>(f.varint); hasSeq = true; break;
            case 10: if (f.type != wire::kVarint) return std::nullopt; m.senderId = asInt32(f); break;
            case 11: if (f.type != wire::kVarint) return std::nullopt; m.receiverId = asInt32(f); break;
            case 13:
                if (f.type != wire::kVarint) return std::nullopt;
                if (f.varint != std::uint64_t(kProtocolVersion)) return std::nullopt;  // чужие версии игнорируем
                hasVersion = true;
                break;
            case 17: { std::string s; if (!readString(f, s)) return std::nullopt; m.gameName = s; break; }
            case 2: if (f.type != wire::kLengthDelimited) return std::nullopt; if (!setBody(PingMsg{})) return std::nullopt; break;
            case 4: if (f.type != wire::kLengthDelimited) return std::nullopt; if (!setBody(AckMsg{})) return std::nullopt; break;
            case 12: if (f.type != wire::kLengthDelimited) return std::nullopt; if (!setBody(DiscoverMsg{})) return std::nullopt; break;
            case 16: if (f.type != wire::kLengthDelimited) return std::nullopt; if (!setBody(LeaveMsg{})) return std::nullopt; break;
            case 3: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                SteerMsg s;
                bool has = false;
                while (pr.next(pf)) if (pf.number == 1) { if (pf.type != wire::kVarint || !toEnumDir(pf.varint, s.direction)) return std::nullopt; has = true; }
                if (!pr.ok() || !has) return std::nullopt;
                if (!setBody(s)) return std::nullopt;
                break;
            }
            case 5: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                StateMsg s;
                bool has = false;
                while (pr.next(pf)) if (pf.number == 1) { if (pf.type != wire::kLengthDelimited || !decodeState(pf.bytes, s.state)) return std::nullopt; has = true; }
                if (!pr.ok() || !has) return std::nullopt;
                if (!setBody(std::move(s))) return std::nullopt;
                break;
            }
            case 6: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                AnnouncementMsg a;
                while (pr.next(pf)) if (pf.number == 1) {
                    GameAnnouncementDto g;
                    if (pf.type != wire::kLengthDelimited || !decodeAnnouncement(pf.bytes, g)) return std::nullopt;
                    a.games.push_back(std::move(g));
                }
                if (!pr.ok()) return std::nullopt;
                if (!setBody(std::move(a))) return std::nullopt;
                break;
            }
            case 7: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                JoinMsg j;
                bool hasName = false, hasGame = false, hasStatus = false;
                while (pr.next(pf)) {
                    if (pf.number == 1) { if (pf.type != wire::kVarint || !toEnumType(pf.varint, j.playerType)) return std::nullopt; }
                    else if (pf.number == 3) { if (!readString(pf, j.playerName)) return std::nullopt; hasName = true; }
                    else if (pf.number == 4) { if (!readString(pf, j.gameName)) return std::nullopt; hasGame = true; }
                    else if (pf.number == 6) { if (pf.type != wire::kVarint || !toEnumStatus(pf.varint, j.requestedStatus)) return std::nullopt; hasStatus = true; }
                }
                if (!pr.ok() || !hasName || !hasGame || !hasStatus) return std::nullopt;
                if (!setBody(std::move(j))) return std::nullopt;
                break;
            }
            case 8: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                ErrorMsg e;
                bool hasText = false, hasSeqRef = false;
                while (pr.next(pf)) {
                    if (pf.number == 1) { if (!readString(pf, e.message)) return std::nullopt; hasText = true; }
                    else if (pf.number == 2) { if (pf.type != wire::kVarint) return std::nullopt; e.requestSeq = static_cast<std::int64_t>(pf.varint); hasSeqRef = true; }
                }
                if (!pr.ok() || !hasText || !hasSeqRef) return std::nullopt;
                if (!setBody(std::move(e))) return std::nullopt;
                break;
            }
            case 9: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                NodeRoleChangeMsg n;
                bool hasOrder = false;
                while (pr.next(pf)) {
                    NodeRole role;
                    if (pf.number == 1) { if (pf.type != wire::kVarint || !toEnumRole(pf.varint, role)) return std::nullopt; n.senderRole = role; }
                    else if (pf.number == 2) { if (pf.type != wire::kVarint || !toEnumRole(pf.varint, role)) return std::nullopt; n.receiverRole = role; }
                    else if (pf.number == 3) { if (pf.type != wire::kVarint) return std::nullopt; n.stateOrder = asInt32(pf); hasOrder = true; }
                }
                if (!pr.ok() || !hasOrder || (!n.senderRole && !n.receiverRole)) return std::nullopt;
                if (!setBody(n)) return std::nullopt;
                break;
            }
            case 15: {
                if (f.type != wire::kLengthDelimited) return std::nullopt;
                Reader pr(f.bytes);
                Field pf;
                PlayerStatusChangeMsg p;
                bool has = false;
                while (pr.next(pf)) if (pf.number == 1) { if (pf.type != wire::kVarint || !toEnumStatus(pf.varint, p.status)) return std::nullopt; has = true; }
                if (!pr.ok() || !has) return std::nullopt;
                if (!setBody(p)) return std::nullopt;
                break;
            }
            default: break;
        }
    }
    if (!r.ok() || !hasSeq || !hasVersion || !hasBody) return std::nullopt;
    if (m.msgSeq < 0) return std::nullopt;
    return m;
}

}