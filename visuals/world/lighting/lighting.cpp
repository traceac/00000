#include "lighting.h"

#include "../../../luavm/core/link.h"
#include "../../../luavm/gate/call_gate.h"
#include "../../../luavm/reflect/reflect.h"
#include "../../../memory/process_reader.h"
#include "../../../offsets/offsets.h"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::world::lighting {
namespace {

namespace O = ::Offsets;
using Clock = std::chrono::steady_clock;

constexpr float k_pi = 3.14159265f;

Config g_cfg;
const char* g_status = "off";

struct V3 {
    float v[3];
};

struct Pair {
    float a;
    float b;
};

enum Id {
    s_clock, s_sun, s_moon, s_ldir,
    s_ambient, s_outdoor, s_shift_top, s_shift_bottom, s_lcol,
    s_bright, s_expo, s_diffuse, s_specular, s_gshadow, s_soft,
    s_fog_col, s_fog_range,
    s_a_col, s_a_decay, s_a_den, s_a_glare, s_a_haze, s_a_off,
    s_bloom_en, s_bloom_i, s_bloom_s, s_bloom_t,
    s_cc_en, s_cc_bri, s_cc_con, s_cc_sat, s_cc_tint,
    s_dof_en, s_dof_far, s_dof_near, s_dof_focus, s_dof_rad,
    s_rays_en, s_rays_i, s_rays_s,
    s_blur_en, s_blur_size,
    s_w_col, s_w_refl, s_w_trans, s_w_size, s_w_speed, s_grass,
    s_count
};

struct Slot {
    std::uintptr_t at = 0;
    std::uint8_t bak[16]{};
    std::uint8_t n = 0;
    bool on = false;
};

Slot g_slot[s_count];

struct Refs {
    std::uint64_t lighting = 0;
    std::uint64_t lighting_vt = 0;
    std::uint64_t sky = 0;
    std::uint64_t atmo = 0;
    std::uint64_t bloom = 0;
    std::uint64_t blur = 0;
    std::uint64_t cc = 0;
    std::uint64_t dof = 0;
    std::uint64_t rays = 0;
    std::uint64_t terrain = 0;
    std::uint64_t rv = 0;
    Clock::time_point at{};
};

Refs g_refs;
const char* g_why = "no lighting";
Clock::time_point g_make_at{};
Clock::time_point g_terrain_next{};
float g_decl = 0.41015f;
bool g_decl_known = false;
bool g_want_sun = false;
bool g_want_sky_obj = false;
float g_sun[3]{};
bool g_sun_ok = false;

bool okp(std::uint64_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

bool rstr(memory::ProcessReader& io, std::uint64_t obj, std::string& out) {
    out.clear();
    if (!okp(obj)) return false;
    std::uint64_t len = 0;
    std::uint64_t cap = 0;
    if (!io.read(obj + 0x10, len) || !io.read(obj + 0x18, cap) || len > 128) return false;
    if (!len) return true;
    std::uint64_t text = obj;
    if (cap >= 16 || len >= 16) {
        if (!io.read(obj, text) || !okp(text)) return false;
    }
    out.resize((std::size_t)len);
    return io.read_bytes((std::uintptr_t)text, out.data(), (std::size_t)len);
}

bool class_of(memory::ProcessReader& io, std::uint64_t inst, std::string& out) {
    std::uint64_t d = 0;
    std::uint64_t n = 0;
    if (!io.read(inst + O::Instance::ClassDescriptor, d) || !okp(d)) return false;
    if (!io.read(d + O::Instance::ClassName, n) || !okp(n)) return false;
    return rstr(io, n, out);
}

bool kids_of(memory::ProcessReader& io, std::uint64_t inst, std::vector<std::uint64_t>& out, std::size_t cap) {
    out.clear();
    std::uint64_t head = 0;
    std::uint64_t first = 0;
    std::uint64_t last = 0;
    if (!io.read(inst + O::Instance::ChildrenStart, head) || !okp(head)) return false;
    if (!io.read(head, first) || !io.read(head + O::Instance::ChildrenEnd, last)) return false;
    if (!okp(first) || last <= first || last - first > 0x100000) return false;
    for (std::uint64_t p = first; p < last && out.size() < cap; p += O::Instance::ChildrenStride) {
        std::uint64_t c = 0;
        if (io.read(p, c) && okp(c)) out.push_back(c);
    }
    return true;
}

std::uint64_t pick(memory::ProcessReader& io, std::uint64_t parent, const char* cls, std::uint64_t prev, std::size_t cap) {
    std::string s;
    std::uint64_t up = 0;
    if (prev && class_of(io, prev, s) && s == cls && io.read(prev + O::Instance::Parent, up) && up == parent) return prev;
    std::vector<std::uint64_t> kids;
    if (!kids_of(io, parent, kids, cap)) return 0;
    for (std::uint64_t k : kids)
        if (class_of(io, k, s) && s == cls) return k;
    return 0;
}

// the terrain is also needed while a value of it still has to be put back
bool need_terrain(const Config& c) {
    return c.water || c.grass || g_slot[s_w_col].on || g_slot[s_w_refl].on || g_slot[s_w_trans].on || g_slot[s_w_size].on ||
           g_slot[s_w_speed].on || g_slot[s_grass].on;
}

bool refresh(memory::ProcessReader& io, std::uintptr_t base, const Config& c, bool force) {
    Refs& r = g_refs;
    const auto now = Clock::now();
    if (!force && r.lighting && now - r.at < std::chrono::milliseconds(500)) {
        std::uint64_t vt = 0;
        return io.read(r.lighting, vt) && vt == r.lighting_vt;
    }
    std::uint64_t front = 0;
    std::uint64_t dm = 0;
    if (!io.read(base + O::FakeDataModel::Pointer, front) || !okp(front) ||
        !io.read(front + O::FakeDataModel::RealDataModel, dm) || !okp(dm)) {
        g_why = "no datamodel";
        return false;
    }
    // the DataModel has over a hundred services and Lighting sits near the middle (index 72 live)
    const std::uint64_t light = pick(io, dm, "Lighting", r.lighting, 1024);
    if (!light) {
        r = Refs{};
        g_why = "no lighting";
        return false;
    }
    if (light != r.lighting) {
        r = Refs{};
        r.lighting = light;
        io.read(light, r.lighting_vt);
    }
    r.at = now;
    std::uint64_t a = 0;
    std::string s;
    if (io.read(light + O::Lighting::Atmosphere, a) && okp(a) && class_of(io, a, s) && s == "Atmosphere") r.atmo = a;
    else r.atmo = pick(io, light, "Atmosphere", r.atmo, 256);
    r.sky = pick(io, light, "Sky", r.sky, 256);
    r.bloom = pick(io, light, "BloomEffect", r.bloom, 256);
    r.blur = pick(io, light, "BlurEffect", r.blur, 256);
    r.cc = pick(io, light, "ColorCorrectionEffect", r.cc, 256);
    r.dof = pick(io, light, "DepthOfFieldEffect", r.dof, 256);
    r.rays = pick(io, light, "SunRaysEffect", r.rays, 256);
    const std::uint64_t prev_terrain = r.terrain;
    r.terrain = 0;
    if (need_terrain(c)) {
        std::uint64_t ws = 0;
        if (io.read(dm + O::DataModel::Workspace, ws) && okp(ws)) {
            // a big place has thousands of workspace children, a miss is not retried for 3 s
            if (prev_terrain || now >= g_terrain_next) {
                r.terrain = pick(io, ws, "Terrain", prev_terrain, 4000);
                if (!r.terrain) g_terrain_next = now + std::chrono::seconds(3);
            }
        }
    }
    std::uint64_t ve = 0;
    std::uint64_t rv = 0;
    r.rv = 0;
    if (io.read(base + O::VisualEngine::Pointer, ve) && okp(ve) && io.read(ve + O::VisualEngine::RenderView, rv) && okp(rv)) r.rv = rv;
    return true;
}

template <typename T>
bool apply(memory::ProcessReader& io, Id id, std::uintptr_t at, bool want, const T& v) {
    static_assert(sizeof(T) <= 16, "slot backup is 16 bytes");
    Slot& s = g_slot[id];
    if (!at) {
        s.on = false;
        return false;
    }
    if (want) {
        if (s.on && s.at != at) s.on = false;
        if (!s.on) {
            if (!io.read_bytes(at, s.bak, sizeof(T))) return false;
            s.at = at;
            s.n = (std::uint8_t)sizeof(T);
            s.on = true;
        }
        T cur{};
        if (!io.read(at, cur)) return false;
        if (!std::memcmp(&cur, &v, sizeof(T))) return false;
        io.write_bytes(at, &v, sizeof(T));
        return true;
    }
    if (!s.on) return false;
    s.on = false;
    if (s.at != at) return false;
    io.write_bytes(at, s.bak, s.n);
    return true;
}

bool any_slot() {
    for (const Slot& s : g_slot)
        if (s.on) return true;
    return false;
}

bool any_want(const Config& c) {
    return c.time || c.sun || c.ambient || c.outdoor || c.shift || c.light || c.bright || c.expo || c.env || c.shadows ||
           c.fog || c.atmo || c.bloom || c.grade || c.dof || c.rays || c.blur || c.water || c.grass;
}

std::uint64_t make(const char* cls, std::uint64_t parent) {
    if (!luavm::open() || !luavm::gate::ready()) return 0;
    const std::uintptr_t creator = luavm::reflect::creator(cls);
    if (!creator) return 0;
    memory::ProcessReader& vio = luavm::io();
    std::uintptr_t vt = 0;
    std::uintptr_t create_fn = 0;
    std::uintptr_t can_fn = 0;
    if (!vio.read(creator, vt) || !vio.read(vt + O::Instance::Creator_create, create_fn) || !vio.read(vt + O::Instance::Creator_isCreatable, can_fn)) return 0;
    std::uint64_t ok = 0;
    if (!luavm::gate::call(can_fn, creator, 0, 0, 0, &ok) || !(ok & 0xFF)) return 0;
    std::uint64_t inst = 0;
    {
        std::lock_guard<std::mutex> lock(luavm::gate::scratch_lock());
        const std::uintptr_t out = luavm::gate::scratch();
        const std::uint8_t zero[16]{};
        vio.write_bytes(out, zero, sizeof(zero));
        std::uint64_t ret = 0;
        if (!luavm::gate::call(create_fn, creator, out, 0, 0, &ret)) return 0;
        vio.read(out, inst);
    }
    if (!okp(inst)) return 0;
    std::uint64_t ret = 0;
    luavm::gate::call(luavm::module() + O::Instance::SetParent, inst, parent, 0, 0, &ret);
    return inst;
}

// a missing object is created once, a failed try waits 15 s (the gate blocks until the game thread runs the call).
// It starts neutral (effect disabled, atmosphere without density) so that putting our backup back leaves it harmless.
// kind: 0 post effect, 1 atmosphere, 2 sky (the engine draws its default sky pass for it)
std::uint64_t ensure(memory::ProcessReader& io, std::uint64_t& slot, const char* cls, int kind) {
    if (slot) return slot;
    const auto now = Clock::now();
    if (now < g_make_at) return 0;
    const std::uint64_t inst = make(cls, g_refs.lighting);
    if (!inst) {
        g_make_at = now + std::chrono::seconds(15);
        return 0;
    }
    if (kind == 1) {
        const float zero[2] = { 0.f, 0.f };
        io.write_bytes(inst + O::Atmosphere::Density, &zero[0], sizeof(float));
        io.write_bytes(inst + O::Atmosphere::Haze, &zero[1], sizeof(float));
    } else if (kind == 0) {
        const std::uint8_t off = 0;
        io.write_bytes(inst + O::PostEffect::Enabled, &off, 1);
    }
    slot = inst;
    return inst;
}

void sun_dir(float az_deg, float el_deg, float out[3]) {
    const float a = az_deg * k_pi / 180.f;
    const float e = el_deg * k_pi / 180.f;
    out[0] = std::cos(e) * std::sin(a);
    out[1] = std::sin(e);
    out[2] = std::cos(e) * std::cos(a);
}

// the engine path of the sun, measured on a live process: (-cos d sin H, cos d cos H, -sin d), H = (hour - 12) * 15 degrees
void sun_clock(float hour, float decl, float out[3]) {
    const float h = (hour - 12.f) * k_pi / 12.f;
    out[0] = -std::cos(decl) * std::sin(h);
    out[1] = std::cos(decl) * std::cos(h);
    out[2] = -std::sin(decl);
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

bool run(memory::ProcessReader& io, std::uintptr_t base, const Config& c) {
    if (!any_want(c) && !any_slot() && !g_want_sun && !g_want_sky_obj) {
        g_status = "off";
        return true;
    }
    if (!refresh(io, base, c, false)) {
        if (!refresh(io, base, c, true)) {
            for (Slot& s : g_slot) s.on = false;
            g_sun_ok = false;
            g_status = g_why;
            return false;
        }
    }
    Refs& r = g_refs;
    const std::uintptr_t L = (std::uintptr_t)r.lighting;
    bool dirty = false;

    if (g_want_sky_obj && !r.sky) ensure(io, r.sky, "Sky", 2);

    if (!g_decl_known && !g_slot[s_sun].on && (c.time || c.sun)) {
        float cur[3]{};
        if (io.read_bytes(L + O::Lighting::SunPosition, cur, sizeof(cur)) && std::fabs(cur[2]) > 0.02f && std::fabs(cur[2]) < 0.99f) {
            g_decl = std::asin(clampf(-cur[2], -1.f, 1.f));
            g_decl_known = true;
        }
    }

    const std::int64_t us = (std::int64_t)((double)clampf(c.clock, 0.f, 24.f) * 3.6e9);
    dirty |= apply(io, s_clock, L + O::Lighting::ClockTime, c.time, us);

    const bool dir = c.time || c.sun;
    V3 sun{}, moon{}, ldir{};
    if (dir) {
        if (c.sun) sun_dir(c.azimuth, c.elevation, sun.v);
        else sun_clock(c.clock, g_decl, sun.v);
        moon = { { -sun.v[0], -sun.v[1], sun.v[2] } };
        ldir = sun.v[1] > -0.05f ? sun : moon;
    }
    dirty |= apply(io, s_sun, L + O::Lighting::SunPosition, dir, sun);
    dirty |= apply(io, s_moon, L + O::Lighting::MoonPosition, dir, moon);
    dirty |= apply(io, s_ldir, L + O::Lighting::LightDirection, dir, ldir);

    const auto col = [](const float (&a)[3]) { return V3{ { a[0], a[1], a[2] } }; };
    dirty |= apply(io, s_ambient, L + O::Lighting::Ambient, c.ambient, col(c.ambient_col));
    dirty |= apply(io, s_outdoor, L + O::Lighting::OutdoorAmbient, c.outdoor, col(c.outdoor_col));
    dirty |= apply(io, s_shift_top, L + O::Lighting::ColorShift_Top, c.shift, col(c.shift_top));
    dirty |= apply(io, s_shift_bottom, L + O::Lighting::ColorShift_Bottom, c.shift, col(c.shift_bottom));
    dirty |= apply(io, s_lcol, L + O::Lighting::LightColor, c.light, col(c.light_col));

    dirty |= apply(io, s_bright, L + O::Lighting::Brightness, c.bright, clampf(c.brightness, 0.f, 20.f));
    dirty |= apply(io, s_expo, L + O::Lighting::ExposureCompensation, c.expo, clampf(c.exposure, -5.f, 5.f));
    dirty |= apply(io, s_diffuse, L + O::Lighting::EnvironmentDiffuseScale, c.env, clampf(c.env_diffuse, 0.f, 4.f));
    dirty |= apply(io, s_specular, L + O::Lighting::EnvironmentSpecularScale, c.env, clampf(c.env_specular, 0.f, 8.f));
    dirty |= apply(io, s_gshadow, L + O::Lighting::GlobalShadows, c.shadows, (std::uint8_t)(c.shadows_on ? 1 : 0));
    dirty |= apply(io, s_soft, L + O::Lighting::ShadowSoftness, c.shadows, clampf(c.softness, 0.f, 1.f));

    const float f_start = clampf(c.fog_start, 0.f, 1000.f);
    float f_end = clampf(c.fog_end, 0.f, 100000.f);
    if (f_end < f_start + 1.f) f_end = f_start + 1.f;
    dirty |= apply(io, s_fog_col, L + O::Lighting::FogColor, c.fog, col(c.fog_col));
    dirty |= apply(io, s_fog_range, L + O::Lighting::FogEnd, c.fog, Pair{ f_end, f_start });

    // an Atmosphere hides the classic fog, so the fog switch drives it as well when the place has one
    const bool at_want = c.atmo || (c.fog && r.atmo != 0);
    if (c.atmo && !r.atmo) ensure(io, r.atmo, "Atmosphere", 1);
    if (r.atmo) {
        const std::uintptr_t A = (std::uintptr_t)r.atmo;
        const bool adv = c.atmo;
        const float span = f_end - f_start;
        const float den = clampf(1.f - span / (span + 420.f), 0.08f, 0.85f);
        const float* col_src = adv ? c.atmo_col : c.fog_col;
        dirty |= apply(io, s_a_col, A + O::Atmosphere::Color, at_want, V3{ { col_src[0], col_src[1], col_src[2] } });
        dirty |= apply(io, s_a_decay, A + O::Atmosphere::Decay, adv, col(c.atmo_decay));
        dirty |= apply(io, s_a_den, A + O::Atmosphere::Density, at_want, adv ? clampf(c.atmo_density, 0.f, 1.f) : den);
        dirty |= apply(io, s_a_glare, A + O::Atmosphere::Glare, adv, clampf(c.atmo_glare, 0.f, 10.f));
        dirty |= apply(io, s_a_haze, A + O::Atmosphere::Haze, at_want, adv ? clampf(c.atmo_haze, 0.f, 10.f) : den * 1.4f);
        dirty |= apply(io, s_a_off, A + O::Atmosphere::Offset, adv, clampf(c.atmo_offset, 0.f, 1.f));
    } else {
        for (Id id : { s_a_col, s_a_decay, s_a_den, s_a_glare, s_a_haze, s_a_off }) g_slot[id].on = false;
    }

    const std::uint8_t one = 1;
    if (c.bloom) ensure(io, r.bloom, "BloomEffect", 0);
    if (r.bloom) {
        const std::uintptr_t E = (std::uintptr_t)r.bloom;
        dirty |= apply(io, s_bloom_en, E + O::BloomEffect::Enabled, c.bloom, one);
        dirty |= apply(io, s_bloom_i, E + O::BloomEffect::Intensity, c.bloom, clampf(c.bloom_intensity, 0.f, 20.f));
        dirty |= apply(io, s_bloom_s, E + O::BloomEffect::Size, c.bloom, clampf(c.bloom_size, 0.f, 120.f));
        dirty |= apply(io, s_bloom_t, E + O::BloomEffect::Threshold, c.bloom, clampf(c.bloom_threshold, 0.f, 4.f));
    }
    if (c.grade) ensure(io, r.cc, "ColorCorrectionEffect", 0);
    if (r.cc) {
        const std::uintptr_t E = (std::uintptr_t)r.cc;
        dirty |= apply(io, s_cc_en, E + O::ColorCorrectionEffect::Enabled, c.grade, one);
        dirty |= apply(io, s_cc_bri, E + O::ColorCorrectionEffect::Brightness, c.grade, clampf(c.grade_brightness, -1.f, 1.f));
        dirty |= apply(io, s_cc_con, E + O::ColorCorrectionEffect::Contrast, c.grade, clampf(c.grade_contrast, -1.f, 1.f));
        dirty |= apply(io, s_cc_sat, E + O::ColorCorrectionEffect::Saturation, c.grade, clampf(c.grade_saturation, -1.f, 1.f));
        dirty |= apply(io, s_cc_tint, E + O::ColorCorrectionEffect::TintColor, c.grade, col(c.grade_tint));
    }
    if (c.dof) ensure(io, r.dof, "DepthOfFieldEffect", 0);
    if (r.dof) {
        const std::uintptr_t E = (std::uintptr_t)r.dof;
        dirty |= apply(io, s_dof_en, E + O::DepthOfFieldEffect::Enabled, c.dof, one);
        dirty |= apply(io, s_dof_far, E + O::DepthOfFieldEffect::FarIntensity, c.dof, clampf(c.dof_far, 0.f, 1.f));
        dirty |= apply(io, s_dof_near, E + O::DepthOfFieldEffect::NearIntensity, c.dof, clampf(c.dof_near, 0.f, 1.f));
        dirty |= apply(io, s_dof_focus, E + O::DepthOfFieldEffect::FocusDistance, c.dof, clampf(c.dof_focus, 0.f, 2000.f));
        dirty |= apply(io, s_dof_rad, E + O::DepthOfFieldEffect::InFocusRadius, c.dof, clampf(c.dof_radius, 0.f, 2000.f));
    }
    if (c.rays) ensure(io, r.rays, "SunRaysEffect", 0);
    if (r.rays) {
        const std::uintptr_t E = (std::uintptr_t)r.rays;
        dirty |= apply(io, s_rays_en, E + O::SunRaysEffect::Enabled, c.rays, one);
        dirty |= apply(io, s_rays_i, E + O::SunRaysEffect::Intensity, c.rays, clampf(c.rays_intensity, 0.f, 1.f));
        dirty |= apply(io, s_rays_s, E + O::SunRaysEffect::Spread, c.rays, clampf(c.rays_spread, 0.f, 1.f));
    }
    if (c.blur) ensure(io, r.blur, "BlurEffect", 0);
    if (r.blur) {
        const std::uintptr_t E = (std::uintptr_t)r.blur;
        dirty |= apply(io, s_blur_en, E + O::BlurEffect::Enabled, c.blur, one);
        dirty |= apply(io, s_blur_size, E + O::BlurEffect::Size, c.blur, clampf(c.blur_size, 0.f, 56.f));
    }

    if (r.terrain) {
        const std::uintptr_t T = (std::uintptr_t)r.terrain;
        dirty |= apply(io, s_w_col, T + O::Terrain::WaterColor, c.water, col(c.water_col));
        dirty |= apply(io, s_w_refl, T + O::Terrain::WaterReflectance, c.water, clampf(c.water_reflect, 0.f, 1.f));
        dirty |= apply(io, s_w_trans, T + O::Terrain::WaterTransparency, c.water, clampf(c.water_trans, 0.f, 1.f));
        dirty |= apply(io, s_w_size, T + O::Terrain::WaterWaveSize, c.water, clampf(c.wave_size, 0.f, 1.f));
        dirty |= apply(io, s_w_speed, T + O::Terrain::WaterWaveSpeed, c.water, clampf(c.wave_speed, 0.f, 100.f));
        dirty |= apply(io, s_grass, T + O::Terrain::GrassLength, c.grass, clampf(c.grass_length, 0.f, 1.f));
    } else {
        for (Id id : { s_w_col, s_w_refl, s_w_trans, s_w_size, s_w_speed, s_grass }) g_slot[id].on = false;
    }

    if (dirty && r.rv) {
        const std::uint8_t zero = 0;
        io.write_bytes((std::uintptr_t)r.rv + O::RenderView::LightingValid, &zero, 1);
    }
    if (g_want_sun) {
        float cur[3]{};
        g_sun_ok = io.read_bytes(L + O::Lighting::SunPosition, cur, sizeof(cur)) && (cur[0] != 0.f || cur[1] != 0.f || cur[2] != 0.f);
        if (g_sun_ok) std::memcpy(g_sun, cur, sizeof(cur));
    }
    g_status = any_want(c) ? "on" : "off";
    return true;
}

// presets are plain assignments to the config, the switches they need are turned on
struct Preset {
    const char* name;
    void (*fill)(Config&);
};

void set3(float (&d)[3], float r, float g, float b) {
    d[0] = r;
    d[1] = g;
    d[2] = b;
}

void p_sunset(Config& c) {
    c.time = true; c.clock = 18.4f;
    c.sun = true; c.azimuth = 235.f; c.elevation = 7.f;
    c.light = true; set3(c.light_col, 1.00f, 0.55f, 0.28f);
    c.ambient = true; set3(c.ambient_col, 0.34f, 0.24f, 0.30f);
    c.outdoor = true; set3(c.outdoor_col, 0.45f, 0.32f, 0.38f);
    c.shift = true; set3(c.shift_top, 0.12f, 0.05f, 0.00f); set3(c.shift_bottom, 0.00f, 0.03f, 0.12f);
    c.bright = true; c.brightness = 2.4f;
    c.fog = true; c.fog_start = 40.f; c.fog_end = 900.f; set3(c.fog_col, 0.95f, 0.62f, 0.45f);
    c.bloom = true; c.bloom_intensity = 1.4f; c.bloom_size = 28.f; c.bloom_threshold = 0.85f;
    c.rays = true; c.rays_intensity = 0.35f; c.rays_spread = 0.9f;
    c.grade = true; c.grade_contrast = 0.12f; c.grade_saturation = 0.18f; set3(c.grade_tint, 1.00f, 0.93f, 0.88f);
}

void p_golden(Config& c) {
    c.time = true; c.clock = 16.9f;
    c.sun = true; c.azimuth = 215.f; c.elevation = 20.f;
    c.light = true; set3(c.light_col, 1.00f, 0.82f, 0.55f);
    c.ambient = true; set3(c.ambient_col, 0.40f, 0.36f, 0.30f);
    c.outdoor = true; set3(c.outdoor_col, 0.50f, 0.45f, 0.38f);
    c.bright = true; c.brightness = 2.8f;
    c.fog = true; c.fog_start = 60.f; c.fog_end = 1500.f; set3(c.fog_col, 0.90f, 0.84f, 0.70f);
    c.bloom = true; c.bloom_intensity = 1.0f; c.bloom_size = 24.f; c.bloom_threshold = 0.9f;
    c.rays = true; c.rays_intensity = 0.25f; c.rays_spread = 1.f;
    c.grade = true; c.grade_contrast = 0.08f; c.grade_saturation = 0.15f; set3(c.grade_tint, 1.00f, 0.96f, 0.90f);
}

void p_fog(Config& c) {
    c.time = true; c.clock = 6.8f;
    c.sun = true; c.azimuth = 100.f; c.elevation = 10.f;
    c.light = true; set3(c.light_col, 0.85f, 0.90f, 1.00f);
    c.ambient = true; set3(c.ambient_col, 0.45f, 0.50f, 0.56f);
    c.outdoor = true; set3(c.outdoor_col, 0.48f, 0.53f, 0.60f);
    c.bright = true; c.brightness = 1.8f;
    c.atmo = true; set3(c.atmo_col, 0.74f, 0.78f, 0.84f); set3(c.atmo_decay, 0.60f, 0.66f, 0.74f);
    c.atmo_density = 0.55f; c.atmo_haze = 2.2f; c.atmo_glare = 0.3f; c.atmo_offset = 0.f;
    c.fog = true; c.fog_start = 0.f; c.fog_end = 220.f; set3(c.fog_col, 0.72f, 0.76f, 0.82f);
    c.rays = true; c.rays_intensity = 0.2f; c.rays_spread = 1.f;
    c.bloom = true; c.bloom_intensity = 0.9f; c.bloom_size = 30.f; c.bloom_threshold = 0.9f;
}

void p_overcast(Config& c) {
    c.time = true; c.clock = 13.f;
    c.light = true; set3(c.light_col, 0.62f, 0.67f, 0.72f);
    c.ambient = true; set3(c.ambient_col, 0.50f, 0.53f, 0.58f);
    c.outdoor = true; set3(c.outdoor_col, 0.52f, 0.56f, 0.62f);
    c.bright = true; c.brightness = 2.2f;
    c.shadows = true; c.shadows_on = true; c.softness = 0.8f;
    c.fog = true; c.fog_start = 0.f; c.fog_end = 650.f; set3(c.fog_col, 0.58f, 0.62f, 0.68f);
    c.env = true; c.env_diffuse = 0.6f; c.env_specular = 2.2f;
    c.grade = true; c.grade_contrast = 0.12f; c.grade_saturation = -0.22f; set3(c.grade_tint, 0.92f, 0.96f, 1.00f);
    c.water = true; set3(c.water_col, 0.10f, 0.22f, 0.26f); c.water_reflect = 1.f; c.water_trans = 0.55f; c.wave_size = 0.4f; c.wave_speed = 18.f;
}

void p_neon(Config& c) {
    c.time = true; c.clock = 0.f;
    c.light = true; set3(c.light_col, 0.35f, 0.45f, 1.00f);
    c.ambient = true; set3(c.ambient_col, 0.18f, 0.10f, 0.34f);
    c.outdoor = true; set3(c.outdoor_col, 0.22f, 0.12f, 0.40f);
    c.shift = true; set3(c.shift_top, 0.30f, 0.00f, 0.50f); set3(c.shift_bottom, 0.00f, 0.25f, 0.40f);
    c.bright = true; c.brightness = 2.f;
    c.fog = true; c.fog_start = 20.f; c.fog_end = 520.f; set3(c.fog_col, 0.12f, 0.05f, 0.25f);
    c.bloom = true; c.bloom_intensity = 2.2f; c.bloom_size = 36.f; c.bloom_threshold = 0.6f;
    c.grade = true; c.grade_contrast = 0.2f; c.grade_saturation = 0.35f; set3(c.grade_tint, 0.95f, 0.85f, 1.00f);
}

void p_blood(Config& c) {
    c.time = true; c.clock = 23.3f;
    c.light = true; set3(c.light_col, 1.00f, 0.12f, 0.08f);
    c.ambient = true; set3(c.ambient_col, 0.28f, 0.03f, 0.04f);
    c.outdoor = true; set3(c.outdoor_col, 0.32f, 0.04f, 0.05f);
    c.shift = true; set3(c.shift_top, 0.35f, 0.00f, 0.00f); set3(c.shift_bottom, 0.18f, 0.00f, 0.00f);
    c.bright = true; c.brightness = 2.2f;
    c.env = true; c.env_diffuse = 0.25f; c.env_specular = 0.6f;
    c.fog = true; c.fog_start = 10.f; c.fog_end = 360.f; set3(c.fog_col, 0.30f, 0.02f, 0.03f);
    c.bloom = true; c.bloom_intensity = 1.3f; c.bloom_size = 30.f; c.bloom_threshold = 0.8f;
    c.grade = true; c.grade_contrast = 0.25f; c.grade_saturation = 0.1f; set3(c.grade_tint, 1.00f, 0.80f, 0.80f);
}

void p_frozen(Config& c) {
    c.time = true; c.clock = 11.f;
    c.light = true; set3(c.light_col, 0.78f, 0.92f, 1.00f);
    c.ambient = true; set3(c.ambient_col, 0.40f, 0.52f, 0.64f);
    c.outdoor = true; set3(c.outdoor_col, 0.46f, 0.58f, 0.70f);
    c.bright = true; c.brightness = 2.6f;
    c.fog = true; c.fog_start = 30.f; c.fog_end = 700.f; set3(c.fog_col, 0.72f, 0.86f, 0.96f);
    c.bloom = true; c.bloom_intensity = 1.1f; c.bloom_size = 26.f; c.bloom_threshold = 0.9f;
    c.grade = true; c.grade_saturation = -0.1f; c.grade_contrast = 0.08f; set3(c.grade_tint, 0.88f, 0.96f, 1.00f);
    c.water = true; set3(c.water_col, 0.45f, 0.75f, 0.85f); c.water_reflect = 1.f; c.water_trans = 0.5f; c.wave_size = 0.1f; c.wave_speed = 4.f;
}

void p_full(Config& c) {
    c.ambient = true; set3(c.ambient_col, 1.f, 1.f, 1.f);
    c.outdoor = true; set3(c.outdoor_col, 1.f, 1.f, 1.f);
    c.bright = true; c.brightness = 3.f;
    c.shadows = true; c.shadows_on = false;
    c.fog = true; c.fog_start = 0.f; c.fog_end = 100000.f;
}

const Preset k_presets[] = {
    { "sunset", p_sunset }, { "golden hour", p_golden }, { "foggy morning", p_fog }, { "overcast", p_overcast },
    { "night neon", p_neon }, { "blood moon", p_blood }, { "frozen", p_frozen }, { "fullbright", p_full },
};

} // namespace

Config& cfg() { return g_cfg; }

int preset_count() { return (int)(sizeof(k_presets) / sizeof(k_presets[0])); }

const char* preset_name(int i) { return i >= 0 && i < preset_count() ? k_presets[i].name : ""; }

void apply_preset(int i) {
    if (i < 0 || i >= preset_count()) return;
    Config c;
    k_presets[i].fill(c);
    g_cfg = c;
}

void want_sky_object(bool want) { g_want_sky_obj = want; }

bool sun_direction(float (&out)[3]) {
    if (!g_sun_ok) return false;
    std::memcpy(out, g_sun, sizeof(out));
    return true;
}

void tick(memory::ProcessReader& io, std::uintptr_t base, double dt, bool want_sun) {
    g_want_sun = want_sun;
    Config& live = g_cfg;
    if (live.time && live.speed != 0.f) {
        float t = live.clock + live.speed * (float)dt;
        t = std::fmod(t, 24.f);
        if (t < 0.f) t += 24.f;
        live.clock = t;
    }
    const Config c = live;
    run(io, base, c);
}

void stop(memory::ProcessReader& io, std::uintptr_t base) {
    if (base && any_slot()) run(io, base, Config{});
    forget();
}

void forget() {
    for (Slot& s : g_slot) s = Slot{};
    g_refs = Refs{};
    g_decl_known = false;
    g_sun_ok = false;
    g_status = "off";
}

const char* status() { return g_status; }

} // namespace cheat::world::lighting
