#pragma once
#include <string>

namespace snakes {

// Неизменяемые параметры игры. Значения по умолчанию совпадают со схемой .proto.
struct GameConfig {
    int width = 40;
    int height = 30;
    int foodStatic = 1;
    int stateDelayMs = 1000;

    // Проверка диапазонов (protobuf их не проверяет). При ошибке возвращает false и пишет причину.
    bool validate(std::string* why = nullptr) const {
        auto fail = [&](const char* m) {
            if (why) *why = m;
            return false;
        };
        if (width < 10 || width > 100) return fail("ширина поля должна быть от 10 до 100");
        if (height < 10 || height > 100) return fail("высота поля должна быть от 10 до 100");
        if (foodStatic < 0 || foodStatic > 10) return fail("запас еды должен быть от 0 до 10");
        if (stateDelayMs < 100 || stateDelayMs > 3000) return fail("интервал хода должен быть от 100 до 3000 мс");
        return true;
    }
};

}  // namespace snakes
