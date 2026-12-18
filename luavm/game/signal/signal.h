#pragma once

#include <cstdint>
#include <string>

struct lua_State;

namespace cheat::luavm::game::signal {
void open(lua_State* L);
bool index(lua_State* L, std::uint64_t inst, const char* key);
void poll(lua_State* L);
// raw property writes never reach the engine Changed signal, so the assignment raises it here
void changed(lua_State* L, std::uint64_t inst, const char* name);
void release(lua_State* L);
void shutdown();
} // namespace cheat::luavm::game::signal
