#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cheat::luavm::game {
bool read_class(std::uint64_t inst, std::string& out);
bool read_name(std::uint64_t inst, std::string& out);
std::uint64_t parent_of(std::uint64_t inst);
bool children(std::uint64_t inst, std::vector<std::uint64_t>& out);
} // namespace cheat::luavm::game
