#pragma once

struct lua_State;

namespace cheat::luavm::game {
int wait_for_child(lua_State* L);
} // namespace cheat::luavm::game
