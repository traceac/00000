#pragma once

#include <cstdint>

namespace cheat::cache { struct Snapshot; }
namespace cheat::memory { class ProcessReader; }

namespace cheat::infjump {
void tick(memory::ProcessReader& io, const cache::Snapshot* snap);
}
