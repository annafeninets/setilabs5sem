#include "model/Snake.hpp"

#include <algorithm>

namespace snakes {

bool Snake::occupies(Point p) const { return std::find(cells_.begin(), cells_.end(), p) != cells_.end(); }

bool Snake::turn(Direction d, const Field& field) {
    if (cells_.size() >= 2 && field.step(head(), d) == cells_[1]) return false;
    pending_ = d;
    return true;
}

void Snake::advance(Point newHead, bool grow) {
    // Направление головы — фактическое направление последнего шага.
    direction_ = nextDirection();
    pending_.reset();
    cells_.push_front(newHead);
    if (!grow) cells_.pop_back();
}

}  // namespace snakes
