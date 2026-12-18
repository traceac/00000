#pragma once

#include <cstddef>
#include <cstdint>

namespace cheat::luavm::gate {
std::size_t page_size();
bool executable_page(unsigned long protect);
bool write_protected(std::uintptr_t address, const void* data, std::size_t size);
} // namespace cheat::luavm::gate
