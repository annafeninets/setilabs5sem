#pragma once
#include <cwchar>
#include <string>

namespace snakes::ui {

// Клавиша: либо символ (wide), либо функциональная клавиша ncurses.
struct Key {
    bool isChar = false;
    wint_t code = 0;
};

// Экран интерфейса (паттерн «Состояние»/«Стратегия»): обрабатывает клавиши и рисует себя.
class Screen {
public:
    virtual ~Screen() = default;
    virtual void handleKey(const Key& k) = 0;
    virtual void draw() = 0;
};

}  // namespace snakes::ui
