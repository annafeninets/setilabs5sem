#pragma once
#include <string>

#include "core/Types.hpp"

namespace snakes {

struct GameConfig {
    int width = limits::kDefaultWidth;
    int height = limits::kDefaultHeight;
    int foodStatic = limits::kDefaultFoodStatic;
    int stateDelayMs = limits::kDefaultStateDelayMs;

    bool validate(std::string* why = nullptr) const {
        auto fail = [&](const char* m) {
            if (why) *why = m;
            return false;
        };
        if (width < limits::kFieldMin || width > limits::kFieldMax)
            return fail("ширина поля должна быть от 10 до 100");
        if (height < limits::kFieldMin || height > limits::kFieldMax)
            return fail("высота поля должна быть от 10 до 100");
        if (foodStatic < limits::kFoodStaticMin || foodStatic > limits::kFoodStaticMax)
            return fail("запас еды должен быть от 0 до 10");
        if (stateDelayMs < limits::kStateDelayMinMs || stateDelayMs > limits::kStateDelayMaxMs)
            return fail("интервал хода должен быть от 100 до 3000 мс");
        return true;
    }
};

}  // namespace snakes
