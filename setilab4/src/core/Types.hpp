#pragma once
// Базовые типы предметной области, общие для всех слоёв (протокол, модель, сеть, UI).
#include <cstdint>

namespace snakes {

enum class NodeRole : int { Normal = 0, Master = 1, Deputy = 2 };
enum class PlayerStatus : int { Playing = 0, Viewing = 1 };
enum class PlayerType : int { Human = 0, Robot = 1 };
enum class Direction : int { Up = 1, Down = 2, Left = 3, Right = 4 };

// Ограничения из задания.
constexpr int kMaxParticipants = 6;
constexpr int kMaxSnakes = 4;
constexpr int kMinSnakeLength = 2;
constexpr int kMaxSnakeLength = 32;
constexpr std::size_t kMaxPlayerNameBytes = 24;
constexpr std::size_t kMaxGameNameBytes = 32;
constexpr std::size_t kMaxErrorBytes = 128;
constexpr std::size_t kMaxDatagramBytes = 1200;
constexpr std::int32_t kProtocolVersion = 2;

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

}  // namespace snakes
