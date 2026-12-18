#include "player_cache.h"

#include <chrono>

namespace cheat::cache {
PlayerCache::PlayerCache(SnapshotStore& store) : store_(store) {}

PlayerCache::~PlayerCache() { stop(); }

void PlayerCache::start() {
    if (running_.exchange(true)) return;
    worker_ = std::thread(&PlayerCache::run, this);
}

void PlayerCache::stop() {
    if (!running_.exchange(false)) return;
    if (worker_.joinable()) worker_.join();
}

void PlayerCache::run() {
    while (running_) {
        store_.publish(collect());
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

Snapshot PlayerCache::collect() {
    auto result = provider_.collect();
    result.sequence = sequence_.fetch_add(1) + 1;
    return result;
}
} // namespace cheat::cache
