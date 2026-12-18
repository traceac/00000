#include "batch.h"
#include "../../gate/call_gate.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace cheat::luavm::game {
thread_local Batch g_batch;

int batch(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_settop(L, 1);
    if (g_batch.on) {
        lua_call(L, 0, 0);
        return 0;
    }
    g_batch.on = true;
    g_batch.cmds.clear();
    const int rc = lua_pcall(L, 0, 0, 0);
    g_batch.on = false;
    std::vector<gate::Cmd> cmds;
    cmds.swap(g_batch.cmds);
    const bool ok = cmds.empty() || gate::call_many(cmds);
    if (rc != LUA_OK) return lua_error(L);
    if (!ok) return luaL_error(L, "batch failed: %s", gate::status());
    return 0;
}
} // namespace cheat::luavm::game
