#pragma once

#include <cstdint>
#include <vector>

namespace cheat::luavm::render_step {
std::vector<std::uint8_t> render_thunk(std::uintptr_t step, std::uintptr_t page);
} // namespace cheat::luavm::render_step
