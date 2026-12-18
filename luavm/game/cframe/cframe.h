#pragma once

struct lua_State;

namespace cheat::luavm::game {
void open_cframe(lua_State* L);
void push_cframe(lua_State* L, const float (&m)[12]);
bool read_cframe(lua_State* L, int idx, float (&m)[12]);
} // namespace cheat::luavm::game
