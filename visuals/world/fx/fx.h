#pragma once

#include "../sky/sky.h"

#include <cstdint>
#include <string>

namespace cheat::world::fx {

// Shader effects: a fullscreen pass over a copy of the scene color and depth, run inside the game's frame
// (see fx.cpp). Every group has its own switch and its own settings, the master switch runs the pass at all.
struct Config {
    bool on = false;

    // world colors
    bool grade = false;
    float exposure = 0.f;
    float contrast = 1.f;
    float saturation = 1.f;
    float tint[3] = { 1.f, 1.f, 1.f };
    float shadow_col[3] = { 0.10f, 0.20f, 0.45f };
    float shadow_amt = 0.f;
    float high_col[3] = { 1.00f, 0.70f, 0.40f };
    float high_amt = 0.f;
    float vignette = 0.f;
    float grain = 0.f;

    // fog and atmosphere
    bool fog = false;
    float fog_col[3] = { 0.62f, 0.68f, 0.78f };
    float fog_density = 0.8f;
    float fog_base = 0.f;
    float fog_falloff = 0.015f;
    float fog_sun = 0.5f;
    float sky_haze = 0.8f;
    bool atmo = false;
    float atmo_zenith[3] = { 0.28f, 0.40f, 0.65f };
    float atmo_amount = 0.5f;

    // wet world and reflections
    bool wet = false;
    float wetness = 0.8f;
    float puddles = 0.55f;
    float reflect = 0.9f;
    float sharpness = 0.55f;
    float fresnel = 0.5f;
    bool floor_only = true;
    float ripples = 0.8f;
    float reflect_dist = 140.f;
    int quality = 1;

    // rain and snow
    bool lens = false;
    float lens_amount = 0.5f;
    float lens_size = 1.f;
    bool streaks = false;
    float streak_amount = 0.6f;
    float streak_len = 1.f;
    float streak_col[3] = { 0.75f, 0.85f, 1.f };
    float streak_bright = 1.f;
    bool snow = false;
    float snow_amount = 0.6f;
    float snow_size = 1.f;
    float wind = 0.3f;
};

Config& cfg();

int preset_count();
const char* preset_name(int i);
// sky style that fits the preset, -1 = leave the sky alone
int preset_sky(int i);
void apply_preset(int i);

// true when the pass has something to do (the sky hook has to be installed for it)
bool wanted();
// true while the pass owns resources in the game (the hook has to stay on until they are released)
bool active();
// runs the state machine of the pass: resources, probing of the game's targets, the per frame lists, the settings image
void tick(const sky::Env& env, bool want, const float (&sun)[3]);
void stop(const sky::Env& env);
void forget();
const char* status();
// one line for the UI: target sizes and formats, pass counters
std::string info();

} // namespace cheat::world::fx
