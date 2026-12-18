#pragma once

#include <cstdint>
#include <string>

struct lua_State;

namespace cheat::luavm::game::variant {
struct Value {
    enum class Kind { nil, boolean, number, text, instance, vector3, vector2, color3, udim2, cframe };
    Kind kind = Kind::nil;
    bool flag = false;
    double number = 0;
    std::string text;
    std::uint64_t inst = 0;
    float f[12]{};
    std::int32_t offset[2]{};
};

// local points at a 0x50 byte Variant copied out of the game
bool decode(const std::uint8_t* local, Value& out);
void push(lua_State* L, const Value& v);
// the destroy function of a Variant that owns something, 0 when there is nothing to release
std::uintptr_t destroy_fn(const std::uint8_t* local);
} // namespace cheat::luavm::game::variant
