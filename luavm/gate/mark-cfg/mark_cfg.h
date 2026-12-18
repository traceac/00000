#pragma once

#include <cstdint>

namespace cheat::luavm::gate {
bool mark_cfg(std::uintptr_t target);
} // namespace cheat::luavm::gate
