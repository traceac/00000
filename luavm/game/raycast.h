#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game::ray {
void open(lua_State* L);
bool index(lua_State* L, std::uint64_t inst, const char* key);
} // namespace cheat::luavm::game::ray
