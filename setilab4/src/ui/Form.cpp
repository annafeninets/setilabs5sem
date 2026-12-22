#include "ui/Form.hpp"

#include "core/Utf8.hpp"
#include "ui/Curses.hpp"

namespace snakes::ui {

Form::Form(std::string title, std::vector<Field> fields, std::function<std::string(const std::vector<Field>&)> onSubmit)
    : title_(std::move(title)), fields_(std::move(fields)), onSubmit_(std::move(onSubmit)) {}

void Form::handleKey(const Key& k) {
    Field& f = fields_[current_];
    if (!k.isChar) {
        if (k.code == KEY_DOWN) current_ = (current_ + 1) % fields_.size();
        else if (k.code == KEY_UP) current_ = (current_ + fields_.size() - 1) % fields_.size();
        else if (k.code == KEY_BACKSPACE) utf8PopBack(f.value);
        return;
    }
    switch (k.code) {
        case 27: closed_ = true; return;  // Esc — отмена
        case '\t': current_ = (current_ + 1) % fields_.size(); return;
        case '\n': case '\r':
            if (current_ + 1 < fields_.size()) { ++current_; return; }
            error_ = onSubmit_(fields_);
            if (error_.empty()) closed_ = true;
            return;
        case 127: case 8: utf8PopBack(f.value); return;
        default: break;
    }
    if (k.code < 32) return;
    if (f.numeric && !(k.code >= '0' && k.code <= '9')) return;
    if (utf8Length(f.value) >= f.maxChars) return;
    appendCodepoint(f.value, k.code);
}

void Form::draw() {
    const int w = std::min(COLS - 2, 64), x0 = (COLS - w) / 2, y0 = std::max(1, (LINES - int(fields_.size()) * 2 - 8) / 2);
    put(y0, x0, title_, A_BOLD);
    put(y0 + 1, x0, "Tab/↑↓ — поле, Enter — далее/подтвердить, Esc — отмена", COLOR_PAIR(kPairDim));
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        int y = y0 + 3 + int(i) * 2;
        bool cur = i == current_;
        put(y, x0, fields_[i].label + ":", cur ? A_BOLD : 0);
        put(y + 1, x0, "[" + pad(fields_[i].value + (cur ? "_" : ""), std::size_t(w - 2)) + "]", cur ? A_REVERSE : 0);
    }
    if (!error_.empty()) put(y0 + 4 + int(fields_.size()) * 2, x0, error_, COLOR_PAIR(kPairBad) | A_BOLD, w);
}

}  // namespace snakes::ui
