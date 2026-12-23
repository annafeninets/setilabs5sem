#include "ui/GameScreen.hpp"

#include <algorithm>
#include <map>

#include "core/Types.hpp"
#include "ui/Curses.hpp"

namespace snakes::ui {

namespace {
int pairFor(int playerId) { return kPairSnake0 + (playerId % 6); }
}  // namespace


void GameScreen::handleKey(const Key& k) {
    if (!k.isChar) {
        switch (k.code) {
            case KEY_UP: ctx_.node.steer(Direction::Up); break;
            case KEY_DOWN: ctx_.node.steer(Direction::Down); break;
            case KEY_LEFT: ctx_.node.steer(Direction::Left); break;
            case KEY_RIGHT: ctx_.node.steer(Direction::Right); break;
            case KEY_F(2): ctx_.cheaterMode = !ctx_.cheaterMode; break;
            default: break;
        }
        return;
    }
    auto view = ctx_.node.view();
    switch (k.code) {
        case 'w': case 'W': case 0x446: case 0x426: ctx_.node.steer(Direction::Up); break;
        case 's': case 'S': case 0x44B: case 0x42B: ctx_.node.steer(Direction::Down); break;
        case 'a': case 'A': case 0x444: case 0x424: ctx_.node.steer(Direction::Left); break;
        case 'd': case 'D': case 0x432: case 0x412: ctx_.node.steer(Direction::Right); break;
        case 'v': case 'V': case 0x43C: case 0x41C:
            if (view)
                ctx_.node.requestStatus(view->selfStatus == PlayerStatus::Playing ? PlayerStatus::Viewing
                                                                                   : PlayerStatus::Playing);
            break;
        case 'l': case 'L': case 0x434: case 0x414: case 'q': case 'Q':
            ctx_.node.leave();
            break;
        case 'r': case 'R': case 0x43A: case 0x41A:
            ctx_.node.toggleRobotInvite();
            break;
        case '~': case '`':
            ctx_.cheaterMode = !ctx_.cheaterMode;
            break;
        case 'f': case 'F':
            if (ctx_.cheaterMode) ctx_.node.cheatForceFood();
            break;
        case 't': case 'T':
            if (ctx_.cheaterMode) ctx_.node.cheatForceStep();
            break;
        case 'm': case 'M':
            if (ctx_.cheaterMode) ctx_.node.cheatUsurpMaster();
            break;
        default: break;
    }
}

void GameScreen::drawBoard(const SessionView& v, int top, int left, int maxCols, int maxRows) {
    const int W = v.config.width, H = v.config.height;
    const int cw = (W * 2 <= maxCols) ? 2 : 1;
    const int vw = std::min(W, maxCols / cw), vh = std::min(H, maxRows);
    if (vw <= 0 || vh <= 0) return;
    Point centre{W / 2, H / 2};
    for (const auto& s : v.snakes)
        if (s.ownerId == v.selfId) centre = s.cells.front();
    const int ox = vw == W ? 0 : centre.x - vw / 2;
    const int oy = vh == H ? 0 : centre.y - vh / 2;
    auto mod = [](int a, int m) {
        int r = a % m;
        return r < 0 ? r + m : r;
    };

    std::map<Point, std::pair<int, bool>> cells;
    for (const auto& s : v.snakes)
        for (std::size_t i = 0; i < s.cells.size(); ++i) cells[s.cells[i]] = {s.ownerId, i == 0};
    std::map<Point, bool> food;
    for (const auto& f : v.foods) food[f] = true;

    for (int j = 0; j < vh; ++j) {
        for (int i = 0; i < vw; ++i) {
            Point p{mod(ox + i, W), mod(oy + j, H)};
            std::string glyph = cw == 2 ? "  " : " ";
            int attr = COLOR_PAIR(kPairBoard);
            auto c = cells.find(p);
            if (c != cells.end()) {
                attr = COLOR_PAIR(pairFor(c->second.first)) | (c->second.second ? A_BOLD : 0);
                glyph = c->second.second ? (cw == 2 ? "◖◗" : "@") : (cw == 2 ? "▓▓" : "#");
            } else if (food.count(p)) {
                attr = COLOR_PAIR(kPairFood) | A_BOLD;
                glyph = cw == 2 ? "● " : "*";
            }
            put(top + j, left + i * cw, glyph, attr);
        }
    }
    if (vw < W || vh < H)
        put(top + vh, left,
            "Показан фрагмент поля " + std::to_string(W) + "×" + std::to_string(H) + " (камера на вашей змейке)",
            COLOR_PAIR(kPairDim));
}

void GameScreen::drawSide(const SessionView& v, int top, int left, int width) {
    put(top, left, "Участники · " + std::to_string(v.players.size()) + "/" + std::to_string(limits::kMaxParticipants)
            + "  (по очкам)",
        A_BOLD);
    put(top + 1, left, pad("", 2) + pad("Имя", 12) + pad("Очки", 7) + pad("Роль", 8) + "Статус", A_UNDERLINE);
    int y = top + 2;
    for (const auto& p : v.players) {
        if (y >= LINES - 4) break;
        const std::string mark = p.isSelf ? "►" : " ";
        std::string name = p.name;
        if (p.isSelf) name += " «вы»";
        std::string line = mark + " " + pad(name, 12) + pad(std::to_string(p.score), 7) + pad(toString(p.role), 8) +
                           toString(p.status);
        int attr = 0;
        if (p.isSelf) attr = COLOR_PAIR(kPairSelect) | A_BOLD | A_REVERSE;
        else if (p.role == NodeRole::Master) attr = COLOR_PAIR(kPairGood) | A_BOLD;
        else if (p.role == NodeRole::Deputy) attr = COLOR_PAIR(kPairSelect);
        put(y++, left, line, attr);
    }
    y += 1;
    put(y++, left, "Еда: " + std::to_string(v.foodOnField) + " / цель " + std::to_string(v.targetFood));
    put(y++, left,
        "Поле " + std::to_string(v.config.width) + "×" + std::to_string(v.config.height) + " · ход " +
            std::to_string(v.config.stateDelayMs) + " мс");
    put(y++, left,
        "MTU " + std::to_string(v.pathMtu) + " · макс. пакет " + std::to_string(v.maxPacketBytes) + " байт"
            + (v.maxPacketBytes < kMaxDatagramBytes ? " ⚠ малый MTU" : ""),
        v.maxPacketBytes < kMaxDatagramBytes ? (COLOR_PAIR(kPairBad) | A_BOLD) : COLOR_PAIR(kPairDim));
    y += 1;
    const bool playing = v.selfStatus == PlayerStatus::Playing;
    put(y++, left, "WASD/стрелки — управление", COLOR_PAIR(kPairDim));
    put(y++, left, std::string("V — ") + (playing ? "смотреть (прекратить играть)" : "вернуться в игру"), A_BOLD);
    put(y++, left, "L — выйти из игры", COLOR_PAIR(kPairBad) | A_BOLD);
    if (v.canInviteRobot)
        put(y++, left,
            "R — робот сервера курса (каждое R = +1, до 6 участников)",
            COLOR_PAIR(kPairDim));
    put(y++, left, "~ / F2 — cheater-mod: " + std::string(ctx_.cheaterMode ? "ВКЛ" : "выкл"),
        ctx_.cheaterMode ? (COLOR_PAIR(kPairGood) | A_BOLD) : COLOR_PAIR(kPairDim));

    if (ctx_.cheaterMode) {
        y += 1;
        put(y++, left, "=== CHEATER-MOD ===", COLOR_PAIR(kPairGood) | A_BOLD);
        put(y++, left, "M — стать MASTER (все игроки остаются)", COLOR_PAIR(kPairBad) | A_BOLD);
        if (v.selfRole == NodeRole::Master) {
            put(y++, left, "F — +еда   T — ход", COLOR_PAIR(kPairSelect) | A_BOLD);
        }
        put(y++, left, "state_order=" + std::to_string(v.stateOrder) + "  next_id=" + std::to_string(v.nextPlayerId));
        put(y++, left, "self id=" + std::to_string(v.selfId) + "  snakes=" + std::to_string(v.snakeCount) + "/" +
                           std::to_string(limits::kMaxSnakes));
        for (const auto& p : v.players) {
            if (y >= LINES - 3) break;
            std::string ep = p.endpoint.isSet() ? p.endpoint.toString() : (p.isSelf ? "(self)" : "-");
            put(y++, left,
                "#" + std::to_string(p.id) + " " + toString(p.role) + "/" + toString(p.status) + " " + ep,
                COLOR_PAIR(kPairDim));
        }
        if (v.selfRole == NodeRole::Master) {
            put(y++, left, "F — force food   T — force step", COLOR_PAIR(kPairSelect) | A_BOLD);
        } else {
            put(y++, left, "(force F/T только у MASTER)", COLOR_PAIR(kPairDim));
        }
    }
    (void)width;
}

void GameScreen::draw() {
    auto v = ctx_.node.view();
    if (!v) return;
    put(0, 1, v->gameName, A_BOLD);
    put(0, 2 + int(utf8Length(v->gameName)) + 1,
        "Поле " + std::to_string(v->config.width) + "×" + std::to_string(v->config.height) + " · ход " +
            std::to_string(v->config.stateDelayMs) + " мс · роль: " + toString(v->selfRole) + " · " +
            (v->selfStatus == PlayerStatus::Playing ? "играете" : "наблюдаете") +
            (ctx_.cheaterMode ? "  [CHEAT]" : ""),
        COLOR_PAIR(kPairDim));
    const int sideW = ctx_.cheaterMode ? 56 : 50;
    const int boardCols = std::max(10, COLS - sideW - 3);
    drawBoard(*v, 2, 1, boardCols, LINES - 6);
    drawSide(*v, 2, std::min(COLS - 1, boardCols + 4), sideW);
    std::string strip;
    if (v->leaving)
        strip = "Выход из игры…";
    else if (v->statusRequestPending)
        strip = "Ожидание подтверждения смены статуса…";
    else if (v->selfStatus == PlayerStatus::Viewing)
        strip = std::string("Вы наблюдаете. ") +
                (v->canReturnToGame ? "Можно вернуться к игре (V), если есть место."
                                    : "Свободных змеек нет: вернуться пока нельзя.");
    else
        strip = "Вы играете.";
    put(LINES - 3, 1, strip, A_BOLD);
    if (ctx_.cheaterMode)
        put(LINES - 2, 1, "CHEAT: ~выкл  M=MASTER  F=+еда  T=ход",
            COLOR_PAIR(kPairGood) | A_BOLD);
    else if (!ctx_.node.notice().empty())
        put(LINES - 2, 1, ctx_.node.notice(),
            COLOR_PAIR(ctx_.node.noticeIsError() ? kPairBad : kPairGood) | A_BOLD);
    if (ctx_.cheaterMode && !ctx_.node.notice().empty())
        put(LINES - 1, 1, ctx_.node.notice(),
            COLOR_PAIR(ctx_.node.noticeIsError() ? kPairBad : kPairGood));
}

void ConnectingScreen::handleKey(const Key& k) {
    if (k.isChar && (k.code == 27 || k.code == 'q' || k.code == 'Q')) ctx_.node.leave();
}

void ConnectingScreen::draw() {
    put(LINES / 2 - 1, 2, "Подключение к игре «" + ctx_.node.currentGameName() + "»…", A_BOLD);
    put(LINES / 2 + 1, 2, "Esc — отменить", COLOR_PAIR(kPairDim));
    if (!ctx_.node.notice().empty()) put(LINES / 2 + 3, 2, ctx_.node.notice(), COLOR_PAIR(kPairBad));
}

}  // namespace snakes::ui
