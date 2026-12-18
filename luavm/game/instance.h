#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game {
void open(lua_State* L);
void push_instance(lua_State* L, std::uint64_t addr);
bool read_instance(lua_State* L, int idx, std::uint64_t& out);
} // namespace cheat::luavm::game
