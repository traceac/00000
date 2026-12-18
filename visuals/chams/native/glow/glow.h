#pragma once

#include <cstdint>

namespace cheat::memory { class ProcessReader; }

namespace cheat::chams::native::glow {

struct Env {
    memory::ProcessReader* io;
    std::uintptr_t state;
    std::uintptr_t device;
    std::uintptr_t ctx;
    std::uintptr_t swap;
    int width;
    int height;
};

struct Params {
    float color[4];
    float size;
    float strength;
    float power;
    float color2[4];
    float size2;
    float strength2;
    float power2;
};

void tick(const Env& env, bool want, const Params& p);
void stop(const Env& env);
void forget();
void set_flag(const Env& env, std::uint32_t bit, bool on);
bool ready();
const char* status();

} // namespace cheat::chams::native::glow
