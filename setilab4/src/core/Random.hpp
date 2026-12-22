#pragma once
#include <random>
#include <vector>

namespace snakes {

// Источник случайности (подменяется в тестах).
class IRandom {
public:
    virtual ~IRandom() = default;
    // Равномерное целое в [0, bound), bound > 0.
    virtual int nextInt(int bound) = 0;

    template <class T>
    void shuffle(std::vector<T>& v) {
        for (std::size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[std::size_t(nextInt(int(i)))]);
    }
};

class MtRandom final : public IRandom {
public:
    explicit MtRandom(std::uint32_t seed = std::random_device{}()) : gen_(seed) {}
    int nextInt(int bound) override { return std::uniform_int_distribution<int>(0, bound - 1)(gen_); }

private:
    std::mt19937 gen_;
};

}  // namespace snakes
