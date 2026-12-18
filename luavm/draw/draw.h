#pragma once

#include <cstdint>

struct lua_State;
struct ImDrawList;
struct HWND__;

namespace cheat::memory {
class ProcessReader;
}

namespace cheat::luavm::draw {
void open(lua_State* L);
void release(int script);
void pump();
void render(ImDrawList* list);
void tick(memory::ProcessReader& io, std::uintptr_t module_base, int w, int h, HWND__* hwnd);
} // namespace cheat::luavm::draw
