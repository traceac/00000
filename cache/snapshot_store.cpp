#include "snapshot_store.h"

namespace cheat::cache {
void SnapshotStore::publish(Snapshot snapshot) {
    auto next = std::make_shared<const Snapshot>(std::move(snapshot));
    std::scoped_lock lock(mutex_);
    snapshot_ = std::move(next);
}

std::shared_ptr<const Snapshot> SnapshotStore::read() const {
    std::scoped_lock lock(mutex_);
    return snapshot_;
}
} // namespace cheat::cache
