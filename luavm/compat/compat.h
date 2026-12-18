#pragma once

struct lua_State;

namespace cheat::luavm::compat {
void open(lua_State* L);
} // namespace cheat::luavm::compat
