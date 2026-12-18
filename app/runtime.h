#pragma once

#include "../cache/player_cache.h"
#include "../console/console.h"
#include "../render/overlay.h"

namespace cheat::app {
class Runtime final {
public:
    bool start();
    void stop();
private:
    cache::SnapshotStore store_;
    cache::PlayerCache cache_{store_};
    render::Overlay overlay_{store_};
    bool started_ = false;
};
} // namespace cheat::app
