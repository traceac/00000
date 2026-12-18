#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

namespace cheat::luavm::gate {
bool call(std::uintptr_t fn, std::uint64_t a0, std::uint64_t a1, std::uint64_t a2, std::uint64_t a3, std::uint64_t* ret, std::uint64_t a4 = 0, std::uint64_t* fret = nullptr, const std::uint64_t* xmm = nullptr);
bool ready();
std::uintptr_t arena(std::size_t size);
std::uintptr_t scratch();
// the batch routine address is stored this far below scratch()
inline constexpr std::uintptr_t k_batch_back = 0x10;
std::mutex& scratch_lock();
void remove();
const char* status();
} // namespace cheat::luavm::gate
