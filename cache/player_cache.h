#pragma once

#include "snapshot_store.h"
#include "../process/game_data_provider.h"

#include <atomic>
#include <thread>
#include <string>

namespace cheat::cache {
class PlayerCache final {
public:
    explicit PlayerCache(SnapshotStore& store);
    ~PlayerCache();
    PlayerCache(const PlayerCache&) = delete;
    PlayerCache& operator=(const PlayerCache&) = delete;
    [[nodiscard]] const std::string& status() const { return provider_.status(); }

    void start();
    void stop();

private:
    void run();
    Snapshot collect();

    SnapshotStore& store_;
    process::GameDataProvider provider_;
    std::atomic_bool running_{false};
    std::thread worker_;
    std::atomic_uint64_t sequence_{0};
};
} // namespace cheat::cache
