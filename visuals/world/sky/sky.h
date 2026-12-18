#pragma once

#include <cstdint>

namespace cheat::memory { class ProcessReader; }

namespace cheat::world::sky {

struct Env {
    memory::ProcessReader* io;
    std::uintptr_t base;
    std::uint64_t dev;
    std::uint64_t ctx;
};

struct Params {
    float mode;
    float clouds;
    float wind;
    float rate;
    float power;
    float exposure;
    float hide;
    float tint[3];
    float res[2];
    // direction toward the sun, the styles light themselves with it (zero vector = default)
    float sun[3];
    // 1 = our shader replaces the game's sky, 0 = only the hook (the shader effects ride on it)
    float replace;
};

int style_count();
const char* style_name(int i);

void tick(const Env& env, bool want, const Params& p);
void stop(const Env& env);
void forget();
bool ready();
const char* status();

// the hook doubles as the frame anchor of the shader effects: they run at the start of every sky group
std::uintptr_t state_page();
bool anchor_ready();
// pre runs at the start of a sky group, post at the first call after it, both are interpreter stubs, 0 = none
void set_fx(const Env& env, std::uint64_t pre, std::uint64_t post);
std::uint64_t orig_psset(const Env& env);
std::uint32_t fx_runs(const Env& env);
std::uint32_t fx_runs2(const Env& env);
std::uint32_t hits(const Env& env);

} // namespace cheat::world::sky
