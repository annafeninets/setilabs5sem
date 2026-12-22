#pragma once
#include <functional>
#include <string>
#include <vector>

#include "ui/Screen.hpp"

namespace snakes::ui {

// Универсальная форма с текстовыми полями. Работает в общем цикле, ничего не блокирует.
class Form final : public Screen {
public:
    struct Field {
        std::string label;
        std::string value;
        std::size_t maxChars = 32;
        bool numeric = false;
    };
    // onSubmit возвращает текст ошибки (форма остаётся открытой) или пустую строку (форма закрывается).
    Form(std::string title, std::vector<Field> fields, std::function<std::string(const std::vector<Field>&)> onSubmit);

    void handleKey(const Key& k) override;
    void draw() override;
    bool closed() const { return closed_; }

private:
    std::string title_;
    std::vector<Field> fields_;
    std::function<std::string(const std::vector<Field>&)> onSubmit_;
    std::size_t current_ = 0;
    std::string error_;
    bool closed_ = false;
};

}  // namespace snakes::ui
