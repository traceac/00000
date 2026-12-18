#pragma once

#include "snapshot.h"

#include <memory>
#include <mutex>

namespace cheat::cache {
class SnapshotStore final {
public:
    void publish(Snapshot snapshot);
    [[nodiscard]] std::shared_ptr<const Snapshot> read() const;

private:
    mutable std::mutex mutex_;
    std::shared_ptr<const Snapshot> snapshot_;
};
} // namespace cheat::cache
