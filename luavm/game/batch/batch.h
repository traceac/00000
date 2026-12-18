#pragma once

#include "../../gate/call-many/call_many.h"

#include <vector>

struct lua_State;

namespace cheat::luavm::game {
struct Batch {
    bool on = false;
    std::vector<gate::Cmd> cmds;
};

extern thread_local Batch g_batch;

int batch(lua_State* L);
} // namespace cheat::luavm::game
