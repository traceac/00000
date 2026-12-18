#pragma once

#include <cstdint>

namespace cheat::memory { class ProcessReader; }

namespace cheat::world::lighting {

// every group has its own switch, a switch that is off leaves the game value alone (and puts our backup back)
struct Config {
    bool time = false;
    float clock = 18.2f;
    float speed = 0.f;

    bool sun = false;
    float azimuth = 235.f;
    float elevation = 9.f;

    bool ambient = false;
    float ambient_col[3] = { 0.30f, 0.26f, 0.34f };
    bool outdoor = false;
    float outdoor_col[3] = { 0.36f, 0.30f, 0.40f };
    bool shift = false;
    float shift_top[3] = { 0.10f, 0.04f, 0.00f };
    float shift_bottom[3] = { 0.00f, 0.03f, 0.10f };
    bool light = false;
    float light_col[3] = { 1.00f, 0.62f, 0.34f };

    bool bright = false;
    float brightness = 3.f;
    bool expo = false;
    float exposure = 0.f;
    bool env = false;
    float env_diffuse = 1.f;
    float env_specular = 1.f;
    bool shadows = false;
    bool shadows_on = true;
    float softness = 0.2f;

    bool fog = false;
    float fog_start = 0.f;
    float fog_end = 450.f;
    float fog_col[3] = { 0.62f, 0.66f, 0.74f };
    bool atmo = false;
    float atmo_col[3] = { 0.78f, 0.78f, 0.78f };
    float atmo_decay[3] = { 0.42f, 0.44f, 0.49f };
    float atmo_density = 0.3f;
    float atmo_glare = 0.f;
    float atmo_haze = 0.f;
    float atmo_offset = 0.25f;

    bool bloom = false;
    float bloom_intensity = 1.f;
    float bloom_size = 24.f;
    float bloom_threshold = 0.95f;
    bool grade = false;
    float grade_brightness = 0.f;
    float grade_contrast = 0.f;
    float grade_saturation = 0.f;
    float grade_tint[3] = { 1.f, 1.f, 1.f };
    bool dof = false;
    float dof_far = 0.75f;
    float dof_near = 0.75f;
    float dof_focus = 40.f;
    float dof_radius = 25.f;
    bool rays = false;
    float rays_intensity = 0.25f;
    float rays_spread = 1.f;
    bool blur = false;
    float blur_size = 8.f;

    bool water = false;
    float water_col[3] = { 0.05f, 0.33f, 0.36f };
    float water_reflect = 1.f;
    float water_trans = 0.3f;
    float wave_size = 0.15f;
    float wave_speed = 10.f;
    bool grass = false;
    float grass_length = 0.7f;
};

Config& cfg();

int preset_count();
const char* preset_name(int i);
void apply_preset(int i);

// advances the clock when speed is set, writes the enabled groups, puts the game value back for disabled ones.
// want_sun keeps reading the sun direction (sky shader) even when no group is enabled
void tick(memory::ProcessReader& io, std::uintptr_t base, double dt, bool want_sun);
// last sun direction read from the game (our own override included), false if there is none yet
bool sun_direction(float (&out)[3]);
// the place has no sky pass: a Sky object is created natively (once, through the call gate) so that the engine draws one
void want_sky_object(bool want);
// put everything back (also used when the game closes)
void stop(memory::ProcessReader& io, std::uintptr_t base);
void forget();
const char* status();

} // namespace cheat::world::lighting
