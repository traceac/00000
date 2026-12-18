#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game {
void open_types(lua_State* L);
void push_vec2(lua_State* L, float x, float y);
bool read_vec2(lua_State* L, int idx, float (&out)[2]);
void push_color(lua_State* L, float r, float g, float b);
bool read_color(lua_State* L, int idx, float (&out)[3]);
bool read_udim2(lua_State* L, int idx, std::uint8_t (&out)[16]);
} // namespace cheat::luavm::game
