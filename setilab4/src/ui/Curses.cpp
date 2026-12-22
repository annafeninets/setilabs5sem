#include "ui/Curses.hpp"

#include <clocale>

namespace snakes::ui {

CursesSession::CursesSession() {
    setlocale(LC_ALL, "");
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    timeout(0);  // чтение клавиш не блокирует цикл
    curs_set(0);
    if (has_colors()) {
        start_color();
        use_default_colors();
        init_pair(kPairBoard, COLOR_WHITE, COLOR_BLUE);
        init_pair(kPairFood, COLOR_RED, COLOR_BLUE);
        const short colors[6] = {COLOR_RED, COLOR_CYAN, COLOR_YELLOW, COLOR_GREEN, COLOR_MAGENTA, COLOR_WHITE};
        for (int i = 0; i < 6; ++i) init_pair(short(kPairSnake0 + i), COLOR_BLACK, colors[i]);
        init_pair(kPairGood, COLOR_GREEN, -1);
        init_pair(kPairBad, COLOR_RED, -1);
        init_pair(kPairDim, COLOR_BLUE, -1);
        init_pair(kPairSelect, COLOR_BLACK, COLOR_CYAN);
    }
}

CursesSession::~CursesSession() { endwin(); }

std::size_t utf8Length(const std::string& s) {
    std::size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
    return n;
}

std::string utf8Clip(const std::string& s, std::size_t n) {
    std::size_t count = 0, i = 0;
    while (i < s.size()) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (count == n) break;
            ++count;
        }
        ++i;
    }
    return s.substr(0, i);
}

void utf8PopBack(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}

void appendCodepoint(std::string& s, wint_t cp) {
    if (cp < 0x80) s.push_back(char(cp));
    else if (cp < 0x800) { s.push_back(char(0xC0 | (cp >> 6))); s.push_back(char(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { s.push_back(char(0xE0 | (cp >> 12))); s.push_back(char(0x80 | ((cp >> 6) & 0x3F))); s.push_back(char(0x80 | (cp & 0x3F))); }
    else { s.push_back(char(0xF0 | (cp >> 18))); s.push_back(char(0x80 | ((cp >> 12) & 0x3F))); s.push_back(char(0x80 | ((cp >> 6) & 0x3F))); s.push_back(char(0x80 | (cp & 0x3F))); }
}

void put(int y, int x, const std::string& text, int attr, int maxChars) {
    if (y < 0 || y >= LINES || x >= COLS) return;
    int room = COLS - x;
    if (maxChars < 0 || maxChars > room) maxChars = room;
    attron(attr);
    mvaddstr(y, x, utf8Clip(text, std::size_t(maxChars)).c_str());
    attroff(attr);
}

std::string pad(const std::string& s, std::size_t width) {
    std::string r = utf8Clip(s, width);
    for (std::size_t n = utf8Length(r); n < width; ++n) r.push_back(' ');
    return r;
}

}  // namespace snakes::ui
