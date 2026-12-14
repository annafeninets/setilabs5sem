#include "ui/LobbyScreen.hpp"

#include <algorithm>

#include "ui/Curses.hpp"

namespace snakes::ui {

std::vector<GameInfo> LobbyScreen::sortedGames() const {
    auto v = ctx_.node.games();
    std::sort(v.begin(), v.end(), [](const GameInfo& a, const GameInfo& b) {
        return a.name != b.name ? a.name < b.name : a.master < b.master;
    });
    return v;
}

void LobbyScreen::openJoinForm(bool watch) {
    auto games = sortedGames();
    if (games.empty()) return;
    GameInfo g = games[std::min(selected_, games.size() - 1)];
    form_ = std::make_unique<Form>(
        std::string(watch ? "Смотреть игру «" : "Играть в «") + g.name + "»",
        std::vector<Form::Field>{{"Ваше имя", ctx_.playerName, 24, false}},
        [this, g, watch](const std::vector<Form::Field>& f) {
            ctx_.playerName = f[0].value;
            return ctx_.node.joinGame(g, f[0].value, watch ? PlayerStatus::Viewing : PlayerStatus::Playing);
        });
}

void LobbyScreen::openCreateForm() {
    form_ = std::make_unique<Form>(
        "Создать игру (вы станете ведущим)",
        std::vector<Form::Field>{{"Название игры", "", 32, false}, {"Ваше имя", ctx_.playerName, 24, false},
                                 {"Ширина поля (10..100)", "40", 3, true}, {"Высота поля (10..100)", "30", 3, true},
                                 {"Запас еды (0..10)", "1", 2, true}, {"Интервал хода, мс (100..3000)", "1000", 4, true}},
        [this](const std::vector<Form::Field>& f) {
            NewGameParams p;
            p.gameName = f[0].value;
            p.playerName = f[1].value;
            ctx_.playerName = f[1].value;
            p.config.width = f[2].value.empty() ? 0 : std::stoi(f[2].value);
            p.config.height = f[3].value.empty() ? 0 : std::stoi(f[3].value);
            p.config.foodStatic = f[4].value.empty() ? -1 : std::stoi(f[4].value);
            p.config.stateDelayMs = f[5].value.empty() ? 0 : std::stoi(f[5].value);
            return ctx_.node.createGame(p);
        });
}

void LobbyScreen::openServerCreateForm() {
    form_ = std::make_unique<Form>(
        "Создать игру на сервере курса (параметры выберет сервер)",
        std::vector<Form::Field>{{"Название игры", "", 32, false}, {"Ваше имя", ctx_.playerName, 24, false}},
        [this](const std::vector<Form::Field>& f) {
            ctx_.playerName = f[1].value;
            return ctx_.node.createGameOnServer(f[0].value, f[1].value);
        });
}

void LobbyScreen::handleKey(const Key& k) {
    if (form_) {
        form_->handleKey(k);
        if (form_->closed()) form_.reset();
        return;
    }
    const std::size_t n = sortedGames().size();
    if (!k.isChar) {
        if (k.code == KEY_UP && selected_ > 0) --selected_;
        if (k.code == KEY_DOWN && selected_ + 1 < n) ++selected_;
        return;
    }
    switch (k.code) {
        case 'q': case 'Q': case 0x439: case 0x419: ctx_.quit = true; break;                       // q / й
        case 'c': case 'C': case 0x441: case 0x421: ctx_.node.clearNotice(); openCreateForm(); break; // с
        case 's': case 'S': case 0x44B: case 0x42B: ctx_.node.clearNotice(); openServerCreateForm(); break;
        case 'v': case 'V': case 0x43C: case 0x41C: ctx_.node.clearNotice(); openJoinForm(true); break;
        case 'p': case 'P': case 0x437: case 0x417: case '\n': case '\r': ctx_.node.clearNotice(); openJoinForm(false); break;
        case 'k': if (selected_ > 0) --selected_; break;
        case 'j': if (selected_ + 1 < n) ++selected_; break;
        default: break;
    }
}

void LobbyScreen::draw() {
    if (form_) { form_->draw(); return; }
    put(0, 1, "Змейка по сети", A_BOLD);
    const bool lan = ctx_.multicastAvailable();
    const bool srv = ctx_.discovery.serverAlive();
    put(1, 1, "●", COLOR_PAIR(lan ? kPairGood : kPairBad));
    put(1, 3, std::string("Локальная сеть: ") + (lan ? "доступна" : "недоступна"));
    put(1, 32, "●", COLOR_PAIR(srv ? kPairGood : kPairBad));
    put(1, 34, std::string("Сервер курса: ") + (srv ? "доступен" : "нет ответа"));
    put(2, 1,
        "MTU " + std::to_string(ctx_.node.pathMtu()) + " · макс. UDP-пакет "
            + std::to_string(ctx_.node.maxPacketBytes()) + " байт (при малом MTU у MASTER State может не уйти)",
        COLOR_PAIR(kPairDim));
    put(3, 1, "Доступные игры (обновляется автоматически)", A_BOLD);
    auto games = sortedGames();
    if (games.empty()) put(5, 3, "Игр пока не найдено. Создайте свою (C) или подождите анонсы.", COLOR_PAIR(kPairDim));
    selected_ = std::min(selected_, games.empty() ? 0 : games.size() - 1);
    for (std::size_t i = 0; i < games.size() && 5 + int(i) * 2 < LINES - 5; ++i) {
        const GameInfo& g = games[i];
        int y = 5 + int(i) * 2;
        bool sel = i == selected_;
        std::string badge = (g.source == GameSource::CourseServer ? "[Сервер курса] " : "[Локальная сеть] ") + g.master.toString();
        put(y, 1, std::string(sel ? "> " : "  ") + pad(g.name, 24) + " " + badge, sel ? A_REVERSE | A_BOLD : A_BOLD);
        put(y + 1, 3, std::to_string(g.participants) + "/6 участников · " + std::to_string(g.snakes) + "/4 змейки · поле " +
                          std::to_string(g.config.width) + "×" + std::to_string(g.config.height) + " · ход " +
                          std::to_string(g.config.stateDelayMs) + " мс" + (g.canJoin ? "" : " · играть нельзя (нет места)"),
            COLOR_PAIR(kPairDim));
    }
    const int h = LINES;
    if (!ctx_.node.notice().empty())
        put(h - 3, 1, ctx_.node.notice(), COLOR_PAIR(ctx_.node.noticeIsError() ? kPairBad : kPairGood) | A_BOLD);
    put(h - 2, 1, "↑/↓ выбор · P/Enter играть · V смотреть · C создать игру · S создать на сервере курса · Q выход");
}

}