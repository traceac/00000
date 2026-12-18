#pragma once

struct lua_State;

namespace cheat::luavm::net {
void open(lua_State* L);
int http_get(lua_State* L);
} // namespace cheat::luavm::net
