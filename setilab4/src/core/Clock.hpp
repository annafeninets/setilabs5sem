#pragma once
#include <chrono>

namespace snakes {

using TimePoint = std::chrono::steady_clock::time_point;
using Millis = std::chrono::milliseconds;

class IClock {
public:
    virtual ~IClock() = default;
    virtual TimePoint now() const = 0;
};

class SteadyClock final : public IClock {
public:
    TimePoint now() const override { return std::chrono::steady_clock::now(); }
};

class ManualClock final : public IClock {
public:
    TimePoint now() const override { return now_; }
    void advance(Millis d) { now_ += d; }

private:
    TimePoint now_ = TimePoint{} + std::chrono::hours(1);
};

}
