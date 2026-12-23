#pragma once
#include <cwchar>
#include <string>

namespace snakes::ui {

struct Key {
    bool isChar = false;
    wint_t code = 0;
};

class Screen {
public:
    virtual ~Screen() = default;
    virtual void handleKey(const Key& k) = 0;
    virtual void draw() = 0;
};

}