#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cheat::luavm::gate {
struct Cmd {
    std::uintptr_t fn = 0;
    std::uint64_t a0 = 0;
    std::uint64_t a1 = 0;
    std::uint8_t raw[0x30]{};
    std::size_t size = 0;
    std::string text;
    bool is_text = false;
};

bool call_many(const std::vector<Cmd>& cmds);
} // namespace cheat::luavm::gate
