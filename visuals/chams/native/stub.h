#pragma once

#include <cstdint>
#include <vector>

namespace cheat::chams::native {
std::vector<std::uint8_t> present_thunk(std::uintptr_t state, std::uintptr_t create, std::uintptr_t interp);
std::vector<std::uint8_t> create_stub(std::uintptr_t state);
std::vector<std::uint8_t> interp_stub(std::uintptr_t state);
std::vector<std::uint8_t> draw_thunk(std::uintptr_t state);
} // namespace cheat::chams::native
