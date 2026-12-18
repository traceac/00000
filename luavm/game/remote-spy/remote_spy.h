#pragma once

#include <string>

struct lua_State;

namespace cheat::luavm::game::spy {
void open(lua_State* L);
void shutdown();
std::string text();
void clear();
} // namespace cheat::luavm::game::spy
