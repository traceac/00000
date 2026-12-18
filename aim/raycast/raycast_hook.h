#pragma once

#include <cstdint>

namespace cheat::memory {
class ProcessReader;
}

namespace cheat::raycast {
bool ensure(memory::ProcessReader& io, std::uintptr_t module);
void aim(memory::ProcessReader& io, float x, float y, float z, float cx, float cy, float cz, bool wallbang);
void clear(memory::ProcessReader& io);
void remove(memory::ProcessReader& io);
// rays the hook has turned toward the target so far
std::uint64_t hits(memory::ProcessReader& io);
const char* status();
}
