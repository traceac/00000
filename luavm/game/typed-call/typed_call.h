#pragma once

#include <cstdint>

struct lua_State;

namespace cheat::luavm::game::typed {
bool index(lua_State* L, std::uint64_t inst, const char* key);
void release(lua_State* L);
void shutdown();
} // namespace cheat::luavm::game::typed
