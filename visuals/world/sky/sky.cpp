#include "sky.h"
#include "sky_hlsl.h"
#include "../../chams/native/state.h"
#include "../../chams/native/stub.h"
#include "../../chams/native/vtable.h"
#include "../../../memory/asm_loader.h"
#include "../../../memory/process_reader.h"
#include "../../../offsets/offsets.h"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")

namespace cheat::world::sky {
namespace {

namespace cn = cheat::chams::native;

const char k_thunk[] =
#include "sky_thunk.asm"
;

constexpr std::uint32_t k_version = 0x31594B53;
constexpr std::size_t k_state_size = 0x1000;
constexpr std::size_t k_desc_at = 0x200;
constexpr std::size_t k_list_ptr = 0x400;
constexpr std::size_t k_list_at = 0x500;
constexpr std::size_t k_image = 160;

#pragma pack(push, 8)
struct State {
    std::uint32_t enabled;
    std::uint32_t version;
    std::uint64_t our_ps;
    std::uint64_t cb;
    std::uint64_t orig_psset;
    std::uint64_t fn_update;
    std::uint64_t fn_pscb;
    std::uint64_t fn_rsget;
    std::uint64_t interp;
    std::uint64_t ve_slot;
    std::uint64_t ret_ps;
    std::uint64_t lo;
    std::uint64_t hi;
    std::uint32_t calls;
    std::uint32_t hits;
    std::uint32_t prev_sky;
    std::uint32_t hit_idx;
    std::uint32_t nvp;
    std::uint32_t pad74;
    std::uint64_t orig_vptr;
    std::uint64_t ctx;
    std::uint64_t dev;
    // the effect pass the thunk calls at the start of a sky group (an interpreter stub, 0 = none), whether our
    // sky shader replaces the game's, how many times the pass was called
    std::uint64_t fx_fn;
    std::uint32_t replace;
    std::uint32_t fx_runs;
    // the second effect pass, called by the first call after a sky group (the sky is drawn by then)
    std::uint64_t fx_fn2;
    std::uint32_t fx_runs2;
    std::uint32_t padac;
    std::uint8_t padb0[0x50];
    float params[16];
    float image[k_image / 4];
};
#pragma pack(pop)

static_assert(offsetof(State, our_ps) == 0x08);
static_assert(offsetof(State, cb) == 0x10);
static_assert(offsetof(State, orig_psset) == 0x18);
static_assert(offsetof(State, fn_update) == 0x20);
static_assert(offsetof(State, fn_pscb) == 0x28);
static_assert(offsetof(State, fn_rsget) == 0x30);
static_assert(offsetof(State, interp) == 0x38);
static_assert(offsetof(State, ve_slot) == 0x40);
static_assert(offsetof(State, ret_ps) == 0x48);
static_assert(offsetof(State, lo) == 0x50);
static_assert(offsetof(State, hi) == 0x58);
static_assert(offsetof(State, calls) == 0x60);
static_assert(offsetof(State, hits) == 0x64);
static_assert(offsetof(State, prev_sky) == 0x68);
static_assert(offsetof(State, hit_idx) == 0x6C);
static_assert(offsetof(State, nvp) == 0x70);
static_assert(offsetof(State, orig_vptr) == 0x78);
static_assert(offsetof(State, fx_fn) == 0x90);
static_assert(offsetof(State, replace) == 0x98);
static_assert(offsetof(State, fx_runs) == 0x9C);
static_assert(offsetof(State, fx_fn2) == 0xA0);
static_assert(offsetof(State, fx_runs2) == 0xA8);
static_assert(offsetof(State, params) == 0x100);
static_assert(offsetof(State, image) == 0x140);
static_assert(sizeof(State) == 0x1E0);

struct List {
    std::uint32_t count;
    std::uint32_t once;
    std::uint64_t pad;
    cn::Entry e[2];
};
static_assert(sizeof(List) == cn::k_list_head + 2 * cn::k_entry);

enum class Stage { off, creating, on };

struct Impl {
    Stage stage = Stage::off;
    std::uintptr_t base = 0;
    std::uint64_t ctx = 0;
    std::uintptr_t state = 0;
    std::uintptr_t vt_mem = 0;
    std::uintptr_t dxbc = 0;
    cn::SlotHook hook;
    std::vector<std::uint8_t> code;
    std::chrono::steady_clock::time_point since{};
    std::chrono::steady_clock::time_point t_hit{};
    std::uint32_t last_hits = 0;
    bool replace = true;
    const char* why = "off";
};

Impl g;
bool g_hold = false;
std::chrono::steady_clock::time_point g_fail{};

bool ok_addr(std::uint64_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

std::uint64_t vt_fn(memory::ProcessReader& io, std::uint64_t obj, std::uintptr_t slot) {
    std::uint64_t vt = 0;
    std::uint64_t fn = 0;
    if (!io.read(obj, vt) || !ok_addr(vt)) return 0;
    if (!io.read(vt + slot * 8, fn) || !ok_addr(fn)) return 0;
    return fn;
}

bool compile_ps(std::vector<std::uint8_t>& out) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    const HRESULT hr = D3DCompile(k_hlsl, sizeof(k_hlsl) - 1, nullptr, nullptr, nullptr, "ps_main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (err) err->Release();
    if (FAILED(hr) || !blob) return false;
    const auto* p = static_cast<const std::uint8_t*>(blob->GetBufferPointer());
    out.assign(p, p + blob->GetBufferSize());
    blob->Release();
    return !out.empty();
}

std::uintptr_t alloc_rw(memory::ProcessReader& io, std::size_t n) {
    return (std::uintptr_t)VirtualAllocEx(io.handle(), nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
}

void fail(const char* why) {
    g.why = why;
    g_hold = true;
    g_fail = std::chrono::steady_clock::now();
}

bool held() {
    return g_hold && std::chrono::steady_clock::now() - g_fail < std::chrono::milliseconds(800);
}

template <typename T>
void put(const Env& env, std::uintptr_t at, const T& v) {
    env.io->write_bytes(at, &v, sizeof(v));
}

void set_enabled(const Env& env, std::uint32_t v) {
    if (g.state) put(env, g.state + offsetof(State, enabled), v);
}

void write_params(const Env& env, const Params& p) {
    float f[16] = {};
    f[0] = (float)(GetTickCount64() % 3600000ull) * 0.001f;
    f[1] = p.mode;
    f[2] = p.hide > 0.5f ? 2.f : 0.f;
    f[4] = p.clouds;
    f[5] = p.wind;
    f[6] = p.rate;
    f[7] = p.power;
    f[8] = p.tint[0];
    f[9] = p.tint[1];
    f[10] = p.tint[2];
    f[11] = p.exposure;
    f[12] = p.res[0];
    f[13] = p.res[1];
    const float sl = std::sqrt(p.sun[0] * p.sun[0] + p.sun[1] * p.sun[1] + p.sun[2] * p.sun[2]);
    if (sl > 1e-4f) {
        f[14] = std::atan2(p.sun[0], p.sun[2]);
        f[15] = std::asin(p.sun[1] / sl > 1.f ? 1.f : p.sun[1] / sl < -1.f ? -1.f : p.sun[1] / sl);
    } else {
        f[14] = 0.6f;
        f[15] = 0.5f;
    }
    env.io->write_bytes(g.state + offsetof(State, params), f, sizeof(f));
}

// a killed run leaves the context pointing at its own vtable clone, put the original back
void drop_stale(const Env& env) {
    memory::ProcessReader& io = *env.io;
    std::uint64_t vt = 0;
    if (!io.read(env.ctx, vt) || !ok_addr(vt)) return;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQueryEx(io.handle(), (void*)vt, &mbi, sizeof(mbi)) || mbi.Type == MEM_IMAGE) return;
    std::uint64_t fn = 0;
    if (!io.read(vt + Offsets::D3D11Context::PSSetShader * 8, fn) || !ok_addr(fn)) return;
    std::uint8_t head[14]{};
    if (!io.read_bytes(fn, head, sizeof(head))) return;
    if (head[0] != 0x49 || head[1] != 0xBA || head[10] != 0x41 || head[11] != 0x83 || head[12] != 0x3A || head[13] != 0x00) return;
    std::uint64_t old_state = 0;
    std::memcpy(&old_state, head + 2, 8);
    State old{};
    if (!io.read_bytes(old_state, &old, offsetof(State, fx_fn)) || old.version != k_version || !ok_addr(old.orig_vptr)) return;
    const std::uint32_t zero = 0;
    io.write_bytes(old_state, &zero, sizeof(zero));
    cn::SlotHook h;
    h.obj = env.ctx;
    h.orig_vptr = (std::uintptr_t)old.orig_vptr;
    h.on = true;
    cn::unhook_slot(io, h);
}

bool build_state(const Env& env, std::uintptr_t interp_at) {
    memory::ProcessReader& io = *env.io;
    std::uint64_t vt = 0;
    io.read(env.ctx, vt);
    State st{};
    st.version = k_version;
    st.orig_psset = vt_fn(io, env.ctx, Offsets::D3D11Context::PSSetShader);
    st.fn_update = vt_fn(io, env.ctx, Offsets::D3D11Context::UpdateSubresource);
    st.fn_pscb = vt_fn(io, env.ctx, Offsets::D3D11Context::PSSetConstantBuffers);
    st.fn_rsget = vt_fn(io, env.ctx, Offsets::D3D11Context::RSGetViewports);
    st.interp = interp_at;
    st.ve_slot = env.base + Offsets::VisualEngine::Pointer;
    st.ret_ps = env.base + Offsets::DeviceContextD3D11::SetProgramPsRet;
    st.lo = env.base + Offsets::Sky::SetupAlt;
    st.hi = env.base + Offsets::Sky::DrawEnd;
    st.orig_vptr = vt;
    st.ctx = env.ctx;
    st.dev = env.dev;
    if (!st.orig_psset || !st.fn_update || !st.fn_pscb || !st.fn_rsget || !ok_addr(vt)) return false;
    if (!io.write_bytes(g.state, &st, sizeof(st))) return false;

    D3D11_BUFFER_DESC d{};
    d.ByteWidth = (UINT)k_image;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (!io.write_bytes(g.state + k_desc_at, &d, sizeof(d))) return false;

    const std::uint64_t create_ps = vt_fn(io, env.dev, Offsets::D3D11Device::CreatePixelShader);
    const std::uint64_t create_buf = vt_fn(io, env.dev, Offsets::D3D11Device::CreateBuffer);
    if (!create_ps || !create_buf) return false;
    List list{};
    list.count = 2;
    list.once = 1;
    list.e[0].fn = create_ps;
    list.e[0].a[0] = env.dev;
    list.e[0].a[1] = g.dxbc;
    list.e[0].a[2] = g.code.size();
    list.e[0].a[4] = g.state + offsetof(State, our_ps);
    list.e[1].fn = create_buf;
    list.e[1].a[0] = env.dev;
    list.e[1].a[1] = g.state + k_desc_at;
    list.e[1].a[3] = g.state + offsetof(State, cb);
    return io.write_bytes(g.state + k_list_at, &list, sizeof(list));
}

void arm(const Env& env) {
    put<std::uint64_t>(env, g.state + k_list_ptr, g.state + k_list_at);
    g.since = std::chrono::steady_clock::now();
    g.stage = Stage::creating;
    g.why = "create";
}

bool install(const Env& env) {
    memory::ProcessReader& io = *env.io;
    if (held()) return false;
    if (!Offsets::Sky::SetupAlt || !Offsets::Sky::DrawEnd) {
        fail("Sky");
        return false;
    }
    if (!Offsets::DeviceContextD3D11::SetProgramPsRet || !Offsets::DeviceContextD3D11::SetProgramCallerStep) {
        fail("DeviceContextD3D11");
        return false;
    }
    if (g.code.empty() && !compile_ps(g.code)) {
        fail("sky shader");
        return false;
    }
    drop_stale(env);
    if (!g.state) g.state = alloc_rw(io, k_state_size);
    if (!g.vt_mem) g.vt_mem = alloc_rw(io, 0x1000);
    if (!g.dxbc) g.dxbc = alloc_rw(io, g.code.size() + 16);
    if (!g.state || !g.vt_mem || !g.dxbc || !io.write_bytes(g.dxbc, g.code.data(), g.code.size())) {
        fail("alloc");
        return false;
    }
    auto ip = cn::interp_stub(g.state);
    auto th = memory::load_asm(k_thunk, { { "state", g.state }, { "step", Offsets::DeviceContextD3D11::SetProgramCallerStep }, { "vm", Offsets::VisualEngine::ViewMatrix } });
    if (ip.empty() || th.empty()) {
        fail("thunk");
        return false;
    }
    const auto align16 = [](std::size_t n) { return (n + 15u) & ~std::size_t(15); };
    const std::size_t nth = align16(th.size());
    const std::size_t nip = align16(ip.size());
    const std::uintptr_t cave = cn::find_cave(io, nth + nip);
    if (!cave) {
        fail("cave");
        return false;
    }
    if (!build_state(env, cave + nth)) {
        fail("gpu meta");
        return false;
    }
    if (!cn::write_exec(io, cave, th.data(), th.size()) || !cn::write_exec(io, cave + nth, ip.data(), ip.size())) {
        fail("write stub");
        return false;
    }
    FlushInstructionCache(io.handle(), (void*)cave, nth + nip);
    cn::mark_cfg(io, cave);
    cn::mark_cfg(io, cave + nth);
    g.hook.obj = (std::uintptr_t)env.ctx;
    g.hook.vt_mem = g.vt_mem;
    arm(env);
    set_enabled(env, 1);
    if (!cn::hook_slot(io, g.hook, (int)Offsets::D3D11Context::PSSetShader, cave)) {
        set_enabled(env, 0);
        g.stage = Stage::off;
        fail("vt");
        return false;
    }
    g.base = env.base;
    g.ctx = env.ctx;
    g.t_hit = g.since;
    g.last_hits = 0;
    g_hold = false;
    return true;
}

void watch(const Env& env) {
    State st{};
    if (!env.io->read_bytes(g.state, &st, offsetof(State, fx_fn))) return;
    const auto now = std::chrono::steady_clock::now();
    if (g.stage == Stage::creating) {
        std::uint64_t list = 1;
        env.io->read(g.state + k_list_ptr, list);
        if (list == 0 && st.our_ps && st.cb) {
            g.stage = Stage::on;
            g.t_hit = now;
            g.why = "on";
        } else if (list == 0 || now - g.since > std::chrono::seconds(5)) {
            set_enabled(env, 0);
            g.stage = Stage::off;
            fail("sky create");
        }
        return;
    }
    if (st.hits != g.last_hits) {
        g.last_hits = st.hits;
        g.t_hit = now;
    }
    g.why = now - g.t_hit > std::chrono::seconds(4) && st.calls > 600 ? "no sky" : g.replace ? "on" : "hook";
}

} // namespace

const char* const k_styles[] = { "storm", "clear", "vaporwave", "aurora", "nebula", "overcast" };

int style_count() { return (int)(sizeof(k_styles) / sizeof(k_styles[0])); }

const char* style_name(int i) { return i >= 0 && i < style_count() ? k_styles[i] : ""; }

void tick(const Env& env, bool want, const Params& p) {
    if (!env.io || !env.base || !env.dev || !env.ctx) want = false;
    if (!want) {
        if (g.stage != Stage::off) set_enabled(env, 0);
        g.stage = Stage::off;
        g.why = "off";
        return;
    }
    if (g.state && (g.base != env.base || g.ctx != env.ctx)) forget();
    if (!g.hook.on) {
        install(env);
        return;
    }
    if (g.stage == Stage::off) {
        if (held()) return;
        State st{};
        env.io->read_bytes(g.state, &st, offsetof(State, fx_fn));
        set_enabled(env, 1);
        if (st.our_ps && st.cb) {
            g.stage = Stage::on;
            g.t_hit = std::chrono::steady_clock::now();
            g.why = "on";
        } else {
            arm(env);
        }
    }
    g.replace = p.replace > 0.5f;
    put<std::uint32_t>(env, g.state + offsetof(State, replace), g.replace ? 1u : 0u);
    write_params(env, p);
    watch(env);
}

std::uintptr_t state_page() { return g.state; }

bool anchor_ready() { return g.hook.on && g.stage == Stage::on; }

void set_fx(const Env& env, std::uint64_t pre, std::uint64_t post) {
    if (!g.state || !env.io) return;
    put<std::uint64_t>(env, g.state + offsetof(State, fx_fn2), post);
    put<std::uint64_t>(env, g.state + offsetof(State, fx_fn), pre);
}

std::uint64_t orig_psset(const Env& env) {
    std::uint64_t fn = 0;
    if (g.state && env.io) env.io->read(g.state + offsetof(State, orig_psset), fn);
    return fn;
}

std::uint32_t fx_runs2(const Env& env) {
    std::uint32_t n = 0;
    if (g.state && env.io) env.io->read(g.state + offsetof(State, fx_runs2), n);
    return n;
}

std::uint32_t fx_runs(const Env& env) {
    std::uint32_t n = 0;
    if (g.state && env.io) env.io->read(g.state + offsetof(State, fx_runs), n);
    return n;
}

std::uint32_t hits(const Env& env) {
    std::uint32_t n = 0;
    if (g.state && env.io) env.io->read(g.state + offsetof(State, hits), n);
    return n;
}

void stop(const Env& env) {
    if (!env.io || !env.io->handle()) return;
    set_enabled(env, 0);
    cn::unhook_slot(*env.io, g.hook);
    g.stage = Stage::off;
    g.why = "off";
}

void forget() {
    g = Impl{};
    g_hold = false;
}

bool ready() {
    return g.stage == Stage::on;
}

const char* status() {
    return g.why;
}

} // namespace cheat::world::sky
