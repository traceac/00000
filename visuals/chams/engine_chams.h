#pragma once

namespace cheat::cache { class SnapshotStore; }

namespace cheat::chams {
void start(cache::SnapshotStore& store);
void stop();
}
