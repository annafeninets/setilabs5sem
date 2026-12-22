#pragma once
#include "ui/UiContext.hpp"

namespace snakes::ui {

// Экран игры: поле, участники (имя/очки/роль/статус отдельными колонками), параметры игры, действия.
class GameScreen final : public Screen {
public:
    explicit GameScreen(UiContext& ctx) : ctx_(ctx) {}
    void handleKey(const Key& k) override;
    void draw() override;

private:
    void drawBoard(const SessionView& v, int top, int left, int maxCols, int maxRows);
    void drawSide(const SessionView& v, int top, int left, int width);
    UiContext& ctx_;
};

// Экран ожидания подключения (Esc отменяет).
class ConnectingScreen final : public Screen {
public:
    explicit ConnectingScreen(UiContext& ctx) : ctx_(ctx) {}
    void handleKey(const Key& k) override;
    void draw() override;

private:
    UiContext& ctx_;
};

}  // namespace snakes::ui
