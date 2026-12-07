#pragma once
#include <string>

namespace snakes {

bool isValidUtf8(const std::string& s);
std::string trim(const std::string& s);
std::string truncateUtf8(const std::string& s, std::size_t maxBytes);

}
