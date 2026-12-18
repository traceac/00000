#pragma once

#include <cstdint>
#include <string>

struct lua_State;

namespace cheat::luavm::render_step {
using DeadFn = bool (*)();

void bind(DeadFn fn);
void open(lua_State* L);
bool index(lua_State* L, std::uint64_t inst, const std::string& cls, const char* key);
void poll(lua_State* L);
bool once(lua_State* L);
void flush(lua_State* L);
void release(lua_State* L);
bool armed(lua_State* L);
bool busy(lua_State* L);
void tick(std::uintptr_t module_base);
void shutdown();
} // namespace cheat::luavm::render_step
