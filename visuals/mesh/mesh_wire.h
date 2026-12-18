#pragma once

#include <cstdint>

namespace cheat::memory {
class ProcessReader;
}

namespace cheat::mesh_wire {
void draw(memory::ProcessReader& io, std::uintptr_t module, float sw, float sh);
}
