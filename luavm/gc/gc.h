#pragma once

struct lua_State;

namespace cheat::luavm::gc {
void open(lua_State* L);
bool hookfunction(lua_State* L);
bool unhook(lua_State* L);
} // namespace cheat::luavm::gc
