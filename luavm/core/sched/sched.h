#pragma once

struct lua_State;

namespace cheat::luavm::sched {
void open(lua_State* L);
void pump(lua_State* L);
bool yield_wait(lua_State* L, double seconds);
void release(lua_State* L);
} // namespace cheat::luavm::sched
