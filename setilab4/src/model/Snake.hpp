#pragma once
#include <deque>
#include <optional>

#include "core/Types.hpp"
#include "model/Field.hpp"

namespace snakes {

class Snake {
public:
    Snake(std::int32_t ownerId, std::deque<Point> cells, Direction direction)
        : ownerId_(ownerId), cells_(std::move(cells)), direction_(direction) {}

    std::int32_t ownerId() const { return ownerId_; }
    const std::deque<Point>& cells() const { return cells_; }
    Point head() const { return cells_.front(); }
    Point tail() const { return cells_.back(); }
    std::size_t length() const { return cells_.size(); }
    Direction direction() const { return direction_; }
    bool occupies(Point p) const;

    bool turn(Direction d, const Field& field);

    Direction nextDirection() const { return pending_.value_or(direction_); }

    Point nextHead(const Field& field) const { return field.step(head(), nextDirection()); }

    void advance(Point newHead, bool grow);

private:
    std::int32_t ownerId_;
    std::deque<Point> cells_;
    Direction direction_;
    std::optional<Direction> pending_;
};

}