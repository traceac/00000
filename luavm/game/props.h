#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game::props {
bool set(lua_State* L, std::uint64_t inst, const char* name, int idx);
bool get(lua_State* L, std::uint64_t inst, const char* name);
} // namespace cheat::luavm::game::props
