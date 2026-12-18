#include "world.h"
#include "fx/fx.h"
#include "lighting/lighting.h"
#include "sky/sky.h"

#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../ui/imgui_ui.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>

namespace cheat::world {
namespace {

memory::ProcessReader g_io;
std::thread g_thread;
std::atomic<bool> g_run{ false };
std::atomic<const char*> g_why{ "off" };

bool ok_addr(std::uint64_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

bool find_device(std::uintptr_t base, sky::Env& env, float* res) {
    std::uint64_t ve = 0, rv = 0, wrap = 0, vt = 0, dev = 0, ctx = 0;
    if (!g_io.read(base + Offsets::VisualEngine::Pointer, ve) || !ok_addr(ve)) return false;
    if (!g_io.read(ve + Offsets::VisualEngine::RenderView, rv) || !ok_addr(rv)) return false;
    if (!g_io.read(rv + Offsets::RenderView::DeviceD3D11, wrap) || !ok_addr(wrap)) return false;
    if (!g_io.read(wrap, vt) || vt != base + Offsets::DeviceD3D11Gfx::VTableRva) return false;
    if (!g_io.read(wrap + Offsets::DeviceD3D11Gfx::DevicePtr, dev) || !ok_addr(dev)) return false;
    if (!g_io.read(wrap + Offsets::DeviceD3D11Gfx::ContextPtr, ctx) || !ok_addr(ctx)) return false;
    env.dev = dev;
    env.ctx = ctx;
    float d[2]{};
    if (g_io.read_bytes(ve + Offsets::VisualEngine::Dimensions, d, sizeof(d))) {
        res[0] = d[0];
        res[1] = d[1];
    }
    return true;
}

void loop() {
    sky::Env env{ &g_io, 0, 0, 0 };
    std::uintptr_t last_base = 0;
    auto last = std::chrono::steady_clock::now();
    while (g_run.load(std::memory_order_relaxed)) {
        if (!g_io.attached()) g_io.attach(L"RobloxPlayerBeta.exe");
        const std::uintptr_t base = g_io.attached() ? g_io.module_base(L"RobloxPlayerBeta.exe") : 0;
        if (!base) {
            sky::forget();
            fx::forget();
            lighting::forget();
            last_base = 0;
            if (g_io.attached()) g_io.detach();
            g_why.store("off", std::memory_order_relaxed);
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }
        last_base = base;
        env.base = base;
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - last).count();
        last = now;
        sky::Params p{};
        p.mode = (float)ui::world_sky_shader;
        p.clouds = ui::storm_clouds;
        p.wind = ui::storm_wind;
        p.rate = ui::storm_rate;
        p.power = ui::storm_power;
        p.exposure = ui::storm_exposure;
        p.hide = ui::storm_hide ? 1.f : 0.f;
        p.replace = 1.f;
        p.tint[0] = ui::storm_tint[0];
        p.tint[1] = ui::storm_tint[1];
        p.tint[2] = ui::storm_tint[2];
        // the sky hook is shared: our sky shader and the shader effects both ride on it
        const bool want_sky = ui::world_sky;
        const bool want_hook = want_sky || fx::wanted() || fx::active();
        lighting::tick(g_io, base, dt, want_hook);
        lighting::sun_direction(p.sun);
        // no sky pass at all in this place: a Sky object makes the engine draw one
        lighting::want_sky_object(want_hook && !std::strcmp(sky::status(), "no sky"));
        const bool found = want_hook && find_device(base, env, p.res);
        if (!found) env.dev = env.ctx = 0;
        p.replace = want_sky ? 1.f : 0.f;
        sky::tick(env, want_hook, p);
        fx::tick(env, fx::wanted(), p.sun);
        g_why.store(want_hook && !found ? "no device" : sky::status(), std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    fx::stop(env);
    sky::stop(env);
    lighting::stop(g_io, last_base);
}

} // namespace

void start() {
    if (g_run.exchange(true)) return;
    g_thread = std::thread(loop);
}

void stop() {
    g_run.store(false);
    if (g_thread.joinable()) g_thread.join();
    if (g_io.attached()) g_io.detach();
}

const char* why() {
    return g_why.load(std::memory_order_relaxed);
}

} // namespace cheat::world
