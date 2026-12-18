#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game::remote {
bool index(lua_State* L, std::uint64_t inst, const char* key);
void open(lua_State* L);
} // namespace cheat::luavm::game::remote
