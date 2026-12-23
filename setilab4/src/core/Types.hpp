#pragma once
#include <cstdint>
#include <string>

namespace snakes {

// --- роли и статусы (протокол v2) ---
enum class NodeRole : int { Normal = 0, Master = 1, Deputy = 2 };
enum class PlayerStatus : int { Playing = 0, Viewing = 1 };
enum class PlayerType : int { Human = 0, Robot = 1 };
enum class Direction : int { Up = 1, Down = 2, Left = 3, Right = 4 };

// --- лимиты протокола / ТЗ ---
namespace limits {
constexpr int kMaxParticipants = 6;
constexpr int kMaxSnakes = 4;
constexpr int kMinSnakeLength = 2;
constexpr int kMaxSnakeLength = 32;
constexpr std::size_t kMaxPlayerNameBytes = 24;
constexpr std::size_t kMaxGameNameBytes = 32;
constexpr std::size_t kMaxErrorBytes = 128;
constexpr std::size_t kMaxDatagramBytes = 1200;
constexpr std::size_t kMaxStateBytes = 1145;
constexpr std::int32_t kProtocolVersion = 2;

constexpr int kFieldMin = 10;
constexpr int kFieldMax = 100;
constexpr int kFoodStaticMin = 0;
constexpr int kFoodStaticMax = 10;
constexpr int kStateDelayMinMs = 100;
constexpr int kStateDelayMaxMs = 3000;

constexpr int kDefaultWidth = 40;
constexpr int kDefaultHeight = 30;
constexpr int kDefaultFoodStatic = 1;
constexpr int kDefaultStateDelayMs = 1000;
}  // namespace limits

// --- сетевые константы ---
namespace netcfg {
constexpr const char* kMulticastGroup = "239.192.0.4";
constexpr std::uint16_t kMulticastPort = 9193;
constexpr const char* kDefaultCourseHost = "snakes.ippolitov.me";
constexpr std::uint16_t kDefaultCoursePort = 9193;
}  // namespace netcfg

// --- тайминги (мс) ---
namespace timing {
constexpr int kRetransmitMs = 100;
constexpr int kPingIdleMs = 100;
constexpr int kPeerTimeoutMs = 1000;
constexpr int kAnnouncementPeriodMs = 1000;
constexpr int kDiscoverPeriodMs = 1000;
constexpr int kCatalogTtlMs = 3000;
constexpr int kJoinConfigTimeoutMs = 5000;
constexpr int kJoinDiscoverPeriodMs = 500;
constexpr int kMasterRecoveryMs = 3000;
constexpr int kLeaveGraceMs = 1000;
constexpr int kQuitGraceMs = 1500;
constexpr int kUiPollMs = 20;
constexpr int kUiRedrawMs = 50;
constexpr int kInterfaceRefreshSec = 5;
constexpr int kServerHeardWindowMs = 5000;
constexpr std::size_t kDedupWindow = 1024;
constexpr std::size_t kMaxPendingPerPeer = 64;
constexpr std::size_t kMaxTrackedPeers = 64;
}  // namespace timing

// короткие имена для обратной совместимости внутри snakes::
using limits::kMaxParticipants;
using limits::kMaxSnakes;
using limits::kMinSnakeLength;
using limits::kMaxSnakeLength;
using limits::kMaxPlayerNameBytes;
using limits::kMaxGameNameBytes;
using limits::kMaxErrorBytes;
using limits::kMaxDatagramBytes;
using limits::kProtocolVersion;

struct Point {
    int x = 0;
    int y = 0;
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Point& o) const { return !(*this == o); }
    bool operator<(const Point& o) const { return y != o.y ? y < o.y : x < o.x; }
};

inline Direction opposite(Direction d) {
    switch (d) {
        case Direction::Up: return Direction::Down;
        case Direction::Down: return Direction::Up;
        case Direction::Left: return Direction::Right;
        case Direction::Right: return Direction::Left;
    }
    return d;
}

inline Point unitVector(Direction d) {
    switch (d) {
        case Direction::Up: return {0, -1};
        case Direction::Down: return {0, 1};
        case Direction::Left: return {-1, 0};
        case Direction::Right: return {1, 0};
    }
    return {0, 0};
}

inline const char* toString(NodeRole r) {
    switch (r) {
        case NodeRole::Normal: return "NORMAL";
        case NodeRole::Master: return "MASTER";
        case NodeRole::Deputy: return "DEPUTY";
    }
    return "?";
}

inline const char* toString(PlayerStatus s) {
    return s == PlayerStatus::Playing ? "PLAYING" : "VIEWING";
}

}  // namespace snakes
