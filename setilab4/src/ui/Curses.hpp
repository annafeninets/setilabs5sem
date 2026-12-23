#pragma once
#include <curses.h>

#include <string>

namespace snakes::ui {

class CursesSession {
public:
    CursesSession();
    ~CursesSession();
    CursesSession(const CursesSession&) = delete;
    CursesSession& operator=(const CursesSession&) = delete;
};

enum Color : short {
    kPairDefault = 0,
    kPairBoard = 1,
    kPairFood = 2,
    kPairSnake0 = 3,
    kPairGood = 9,
    kPairBad = 10,
    kPairDim = 11,
    kPairSelect = 12,
};

std::size_t utf8Length(const std::string& s);
std::string utf8Clip(const std::string& s, std::size_t n);
void utf8PopBack(std::string& s);
void appendCodepoint(std::string& s, wint_t cp);
void put(int y, int x, const std::string& text, int attr = 0, int maxChars = -1);
std::string pad(const std::string& s, std::size_t width);

}