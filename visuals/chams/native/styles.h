#pragma once

namespace cheat::chams::native {

// The index is the case of the pixel shader switch (chams_hlsl.h). glow: the style is self lit and the outline glow
// follows it when "by style" is on.
struct Style {
    const char* name;
    bool glow;
};

constexpr Style k_styles[] = {
    { "flat", false },     // 0
    { "lit", false },      // 1
    { "clay", false },     // 2
    { "glass", false },    // 3
    { "crystal", false },  // 4
    { "ice", false },      // 5
    { "prism", true },     // 6
    { "heat", true },      // 7
    { "core", true },      // 8
    { "toon", false },     // 9
    { "metal", false },    // 10
    { "checker", false },  // 11
    { "stripes", false },  // 12
    { "dots", false },     // 13
    { "camo", false },     // 14
    { "carbon", false },   // 15
    { "thermal", false },  // 16
    { "neon", true },      // 17
    { "plasma", true },    // 18
    { "hologram", true },  // 19
    { "aurora", true },    // 20
    { "lava", true },      // 21
    { "shield", true },    // 22
    { "galaxy", true },    // 23
    { "rainbow", true },   // 24
    { "pulse", true },     // 25
};

constexpr int k_style_count = (int)(sizeof(k_styles) / sizeof(k_styles[0]));

} // namespace cheat::chams::native
