#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game::enum_desc {
bool open(lua_State* L);
bool push_value(lua_State* L, std::uintptr_t desc, int value);
bool read_value(lua_State* L, int idx, int& value);
const char* name_of(lua_State* L, int idx);
} // namespace cheat::luavm::game::enum_desc
