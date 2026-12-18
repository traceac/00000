#pragma once

#include <cstdint>

namespace cheat::cache { struct Snapshot; }
namespace cheat::memory { class ProcessReader; }

namespace cheat::silent {
void tick(memory::ProcessReader& io, std::uintptr_t module, int width, int height, const cache::Snapshot* snap);
}
