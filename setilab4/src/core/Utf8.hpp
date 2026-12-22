#pragma once
#include <string>

namespace snakes {

bool isValidUtf8(const std::string& s);
// Убирает пробельные символы по краям.
std::string trim(const std::string& s);
// Обрезает строку по границе символа UTF-8 так, чтобы влезть в maxBytes.
std::string truncateUtf8(const std::string& s, std::size_t maxBytes);

}  // namespace snakes
