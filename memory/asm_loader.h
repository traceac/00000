#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace cheat::memory {
std::vector<std::uint8_t> load_asm(const char* text, const std::vector<std::pair<std::string, std::uint64_t>>& holes);
} // namespace cheat::memory
