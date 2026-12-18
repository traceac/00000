#pragma once

#include <cstdint>
#include <string>

namespace cheat::luavm::game {
// The string is what the hooked __index returned for LocalPlayer.Name.
// The game's own property getter then returns that string.
bool arm_name_hook(std::uint64_t player, const std::string& text);
std::uint64_t local_player();
} // namespace cheat::luavm::game
