#include "wait_for_child.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <chrono>

namespace cheat::luavm::game {
int wait_for_child(lua_State* L) {
    luaL_checkany(L, 1);
    luaL_checkstring(L, 2);
    const double limit = luaL_optnumber(L, 3, -1.0);
    const auto start = std::chrono::steady_clock::now();
    for (;;) {
        lua_getfield(L, 1, "FindFirstChild");
        lua_pushvalue(L, 1);
        lua_pushvalue(L, 2);
        lua_call(L, 2, 1);
        if (!lua_isnil(L, -1)) return 1;
        lua_pop(L, 1);
        if (limit >= 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= limit) {
            lua_pushnil(L);
            return 1;
        }
        lua_getglobal(L, "wait");
        lua_pushnumber(L, 0.03);
        lua_call(L, 1, 0);
    }
}
} // namespace cheat::luavm::game
