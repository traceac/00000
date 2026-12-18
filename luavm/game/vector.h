#pragma once

struct lua_State;

namespace cheat::luavm::game {
void open_vector(lua_State* L);
void push_vector(lua_State* L, float x, float y, float z);
bool read_vector(lua_State* L, int idx, float (&out)[3]);
} // namespace cheat::luavm::game
