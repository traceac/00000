#pragma once

namespace cheat::cache { class SnapshotStore; }

namespace cheat::chams::native {
void start(cache::SnapshotStore& store);
void stop();
const char* why();
} // namespace cheat::chams::native
