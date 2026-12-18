#include "infjump.h"

#include "../../cache/snapshot.h"
#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../ui/imgui_ui.h"

#include <windows.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>

namespace cheat::infjump {
namespace {

bool ok_ptr(std::uintptr_t p) {
    return p >= 0x10000 && p < 0x7FFFFFFEFFFFull;
}

bool read_rstr(memory::ProcessReader& io, std::uintptr_t addr, std::string& out) {
    out.clear();
    if (!ok_ptr(addr)) return false;
    std::uint64_t len = 0;
    std::uint64_t cap = 0;
    if (!io.read(addr + 0x10, len) || !io.read(addr + 0x18, cap)) return false;
    if (len == 0 || len > 64) return false;
    std::uintptr_t text = addr;
    if (cap >= 16 || len >= 16) {
        if (!io.read(addr, text) || !ok_ptr(text)) return false;
    }
    out.resize(static_cast<std::size_t>(len));
    if (!io.read_bytes(text, out.data(), static_cast<std::size_t>(len))) {
        out.clear();
        return false;
    }
    return true;
}

bool class_name(memory::ProcessReader& io, std::uintptr_t inst, std::string& out) {
    std::uintptr_t desc = 0;
    std::uintptr_t name = 0;
    if (!io.read(inst + Offsets::Instance::ClassDescriptor, desc) || !ok_ptr(desc)) return false;
    if (!io.read(desc + Offsets::Instance::ClassName, name) || !ok_ptr(name)) return false;
    return read_rstr(io, name, out);
}

std::uintptr_t humanoid(memory::ProcessReader& io, std::uintptr_t player) {
    static std::uintptr_t cached_player = 0;
    static std::uintptr_t cached_model = 0;
    static std::uintptr_t cached_hum = 0;
    std::uintptr_t model = 0;
    if (!io.read(player + Offsets::Player::ModelInstance, model) || !ok_ptr(model)) return 0;
    if (player == cached_player && model == cached_model && ok_ptr(cached_hum)) return cached_hum;
    cached_player = player;
    cached_model = model;
    cached_hum = 0;
    std::uintptr_t kids = 0;
    if (!io.read(model + Offsets::Instance::ChildrenStart, kids) || !ok_ptr(kids)) return 0;
    std::uintptr_t start = 0;
    std::uintptr_t finish = 0;
    if (!io.read(kids, start) || !io.read(kids + Offsets::Instance::ChildrenEnd, finish)) return 0;
    if (!ok_ptr(start) || finish <= start || finish - start > 0x2000) return 0;
    const std::size_t n = (finish - start) / Offsets::Instance::ChildrenStride;
    for (std::size_t i = 0; i < n && i < 64; ++i) {
        std::uintptr_t inst = 0;
        if (!io.read(start + i * Offsets::Instance::ChildrenStride, inst) || !ok_ptr(inst)) continue;
        std::string cls;
        if (!class_name(io, inst, cls) || cls != "Humanoid") continue;
        cached_hum = inst;
        break;
    }
    return cached_hum;
}

std::atomic<bool> g_run{ false };
std::atomic<std::uintptr_t> g_hum{ 0 };
std::atomic<std::uintptr_t> g_prim{ 0 };
std::thread g_thread;

void release_hold(memory::ProcessReader& io, std::uintptr_t hum, std::uintptr_t prim) {
    if (!io.attached()) io.attach(L"RobloxPlayerBeta.exe");
    if (!io.attached()) return;
    const unsigned char on = 1;
    if (ok_ptr(hum)) io.write_bytes(hum + Offsets::Humanoid::EvaluateStateMachine, &on, 1);
    unsigned char flags = 0;
    if (ok_ptr(prim) && io.read(prim + Offsets::Primitive::Flags, flags) && (flags & Offsets::PrimitiveFlags::Anchored)) {
        flags = static_cast<unsigned char>(flags & ~Offsets::PrimitiveFlags::Anchored);
        io.write_bytes(prim + Offsets::Primitive::Flags, &flags, 1);
    }
}

bool cam_flat(memory::ProcessReader& io, float& lx, float& lz, float& rx, float& rz) {
    static std::uintptr_t mod = 0;
    if (!mod) mod = io.module_base(L"RobloxPlayerBeta.exe");
    if (!mod) return false;
    std::uintptr_t fake = 0;
    std::uintptr_t dm = 0;
    std::uintptr_t ws = 0;
    std::uintptr_t cam = 0;
    if (!io.read(mod + Offsets::FakeDataModel::Pointer, fake) || !ok_ptr(fake)) return false;
    if (!io.read(fake + Offsets::FakeDataModel::RealDataModel, dm) || !ok_ptr(dm)) return false;
    if (!io.read(dm + Offsets::DataModel::Workspace, ws) || !ok_ptr(ws)) return false;
    if (!io.read(ws + Offsets::Workspace::CurrentCamera, cam) || !ok_ptr(cam)) return false;
    float r[9]{};
    if (!io.read_bytes(cam + Offsets::Camera::Rotation, r, sizeof(r))) return false;
    lx = -r[2];
    lz = -r[8];
    rx = r[0];
    rz = r[6];
    const float llen = std::sqrt(lx * lx + lz * lz);
    const float rlen = std::sqrt(rx * rx + rz * rz);
    if (llen < 0.001f || rlen < 0.001f) return false;
    lx /= llen;
    lz /= llen;
    rx /= rlen;
    rz /= rlen;
    return true;
}

void loop() {
    memory::ProcessReader io;
    bool held = false;
    std::uintptr_t last_hum = 0;
    std::uintptr_t last_prim = 0;
    while (g_run.load()) {
        const bool want = ui::inf_jump && (GetAsyncKeyState(ui::inf_jump_key) & 0x8000);
        const bool space = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        const std::uintptr_t hum = g_hum.load();
        const std::uintptr_t prim = g_prim.load();
        if (!want || !space || !ok_ptr(hum) || !ok_ptr(prim)) {
            if (held) {
                release_hold(io, last_hum, last_prim);
                held = false;
            }
            std::this_thread::sleep_for(want ? std::chrono::milliseconds(1) : std::chrono::milliseconds(50));
            continue;
        }
        if (!io.attached()) io.attach(L"RobloxPlayerBeta.exe");
        if (!io.attached()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        float spd = 16.f;
        io.read(hum + Offsets::Humanoid::WalkSpeed, spd);
        if (!std::isfinite(spd) || spd < 1.f) spd = 16.f;
        float lx = 0.f, lz = 0.f, rx = 0.f, rz = 0.f;
        cam_flat(io, lx, lz, rx, rz);
        float x = 0.f, z = 0.f;
        if (GetAsyncKeyState('W') & 0x8000) { x += lx; z += lz; }
        if (GetAsyncKeyState('S') & 0x8000) { x -= lx; z -= lz; }
        if (GetAsyncKeyState('D') & 0x8000) { x += rx; z += rz; }
        if (GetAsyncKeyState('A') & 0x8000) { x -= rx; z -= rz; }
        const float len = std::sqrt(x * x + z * z);
        if (len > 0.001f) { x /= len; z /= len; }
        const unsigned char off = 0;
        const float vel[3] = { x * spd, 80.f, z * spd };
        unsigned char flags = 0;
        if (io.read(prim + Offsets::Primitive::Flags, flags) && (flags & Offsets::PrimitiveFlags::Anchored)) {
            flags = static_cast<unsigned char>(flags & ~Offsets::PrimitiveFlags::Anchored);
            io.write_bytes(prim + Offsets::Primitive::Flags, &flags, 1);
        }
        io.write_bytes(hum + Offsets::Humanoid::EvaluateStateMachine, &off, 1);
        io.write_bytes(prim + Offsets::Primitive::AssemblyLinearVelocity, vel, sizeof(vel));
        last_hum = hum;
        last_prim = prim;
        held = true;
    }
}

void ensure() {
    bool expected = false;
    if (!g_run.compare_exchange_strong(expected, true)) return;
    g_thread = std::thread(loop);
    g_thread.detach();
}

}

void tick(memory::ProcessReader& io, const cache::Snapshot* snap) {
    if (!ui::inf_jump || !io.attached() || !snap) {
        g_hum.store(0);
        g_prim.store(0);
        return;
    }
    ensure();
    std::uintptr_t player = snap->local_player.instance;
    if (!player) {
        for (const auto& p : snap->players)
            if (p.local && p.instance) { player = p.instance; break; }
    }
    std::uintptr_t prim = snap->local_player.root;
    if (!prim) {
        for (const auto& p : snap->players)
            if (p.local && p.root) { prim = p.root; break; }
    }
    g_prim.store(prim);
    g_hum.store(ok_ptr(player) ? humanoid(io, player) : 0);
}

}
