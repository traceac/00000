#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cheat::cache {
struct Part {
    std::uint64_t primitive = 0;
    float size[3]{};
    std::string name;
};

struct Player {
    std::uint64_t instance = 0;
    std::string username;
    std::string display_name;
    float health = 0.0f;
    float max_health = 0.0f;
    bool local = false;
    std::uint64_t root = 0;
    std::vector<Part> parts;
};

struct Snapshot {
    std::uint64_t sequence = 0;
    std::string status;
    Player local_player{};
    std::vector<Player> players;
};
} // namespace cheat::cache
