#pragma once
#include "core/Types.hpp"

namespace snakes {

// Геометрия поля: дискретный тор (противоположные края замкнуты).
class Field {
public:
    Field() = default;
    Field(int width, int height) : w_(width), h_(height) {}

    int width() const { return w_; }
    int height() const { return h_; }
    int cellCount() const { return w_ * h_; }

    Point wrap(Point p) const { return {mod(p.x, w_), mod(p.y, h_)}; }
    Point step(Point p, Direction d) const {
        Point u = unitVector(d);
        return wrap({p.x + u.x, p.y + u.y});
    }
    int index(Point p) const { Point q = wrap(p); return q.y * w_ + q.x; }
    Point fromIndex(int i) const { return {i % w_, i / w_}; }

    // Кратчайшее смещение между соседними клетками (-1, 0 или 1 по каждой оси), с учётом замыкания.
    Point neighbourDelta(Point from, Point to) const {
        return {unwrapDelta(to.x - from.x, w_), unwrapDelta(to.y - from.y, h_)};
    }

private:
    static int mod(int a, int m) { int r = a % m; return r < 0 ? r + m : r; }
    static int unwrapDelta(int d, int size) {
        if (d > size / 2) d -= size;
        if (d < -(size / 2)) d += size;
        return d;
    }
    int w_ = 40;
    int h_ = 30;
};

}  // namespace snakes
