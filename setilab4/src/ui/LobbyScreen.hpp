#pragma once
#include <memory>
#include <vector>

#include "ui/Form.hpp"
#include "ui/UiContext.hpp"

namespace snakes::ui {

// Единый список игр (LAN + сервер курса), создание и присоединение. Обновляется без блокировки.
class LobbyScreen final : public Screen {
public:
    explicit LobbyScreen(UiContext& ctx) : ctx_(ctx) {}
    void handleKey(const Key& k) override;
    void draw() override;

private:
    void openJoinForm(bool watch);
    void openCreateForm();
    void openServerCreateForm();
    std::vector<GameInfo> sortedGames() const;

    UiContext& ctx_;
    std::unique_ptr<Form> form_;
    std::size_t selected_ = 0;
};

}  // namespace snakes::ui
