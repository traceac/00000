#include "native_chams.h"
#include "state.h"
#include "stub.h"
#include "vtable.h"
#include "glow/glow.h"
#include "chams_hlsl.h"
#include "styles.h"

#include "../../../cache/snapshot_store.h"
#include "../../../memory/process_reader.h"
#include "../../../offsets/offsets.h"
#include "../../../ui/imgui_ui.h"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <thread>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")

namespace cheat::chams::native {
namespace {

memory::ProcessReader g_io;
cache::SnapshotStore* g_store = nullptr;
std::thread g_thread;
std::atomic<bool> g_run{ false };
std::atomic<const char*> g_why{ "off" };

struct Hold {
    VtMap map;
    std::uintptr_t state = 0;
    std::uintptr_t geoms = 0;
    std::uintptr_t cave = 0;
    std::size_t cave_n = 0;
    std::uintptr_t create_at = 0;
    std::uintptr_t interp_at = 0;
    std::uintptr_t device = 0;
    std::uintptr_t ctx = 0;
    std::uintptr_t module = 0;
    std::uintptr_t ps_dxbc = 0;
    std::size_t ps_len = 0;
    int stage = 0;
    int ntarget = 0;
    int slot = 0;
    bool hooked = false;
    bool depth_rev = false;
    bool dss_rev = false;
    bool cmd_wait = false;
    bool occl_off = false;
    std::uint8_t occl = 0;
    // both depth states are kept, a flip of the depth direction only switches the pointer (no rebuild, no gap)
    std::uint64_t dss_obj[2]{};
    // farther-than-the-scene depth states, one per depth direction. 1 means create was refused
    std::uint64_t hide_dss[2]{};
    int flip = 0;
    // the size of the screen, the shader measures its pattern coordinates from the center
    int vw = 1920;
    int vh = 1080;
    std::chrono::steady_clock::time_point walls_until{};
    std::chrono::steady_clock::time_point last_ok{};
};

Hold g;
bool g_hold_fail = false;
std::chrono::steady_clock::time_point g_fail{};

bool ok_addr(std::uintptr_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

template <typename T>
bool rd(std::uintptr_t addr, T& out) {
    return g_io.read(addr, out);
}

template <typename T>
bool wr(std::uintptr_t addr, const T& v) {
    return g_io.write_bytes(addr, &v, sizeof(v));
}

void set_why(const char* s) {
    g_why.store(s, std::memory_order_relaxed);
}

void fail(const char* why) {
    set_why(why);
    g_hold_fail = true;
    g_fail = std::chrono::steady_clock::now();
}

void remote_free(std::uintptr_t& p) {
    if (p && g_io.handle()) VirtualFreeEx(g_io.handle(), (void*)p, 0, MEM_RELEASE);
    p = 0;
}

void forget() {
    glow::forget();
    if (g_io.handle()) unhook_vt(g_io, g.map);
    remote_free(g.state);
    remote_free(g.geoms);
    remote_free(g.map.vt_mem);
    remote_free(g.ps_dxbc);
    g = {};
}

bool device_offsets() {
    return Offsets::DeviceD3D11Gfx::VTableRva && Offsets::DeviceD3D11Gfx::DevicePtr &&
        Offsets::DeviceD3D11Gfx::ContextPtr && Offsets::DeviceD3D11Gfx::SwapChainPtr &&
        Offsets::DeviceD3D11Gfx::ContextObj && Offsets::DeviceContextD3D11::CtxPtr && Offsets::DeviceContextD3D11::DrawSlot;
}

std::uintptr_t visual_engine(std::uintptr_t base) {
    std::uintptr_t ve = 0;
    if (!base || !rd(base + Offsets::VisualEngine::Pointer, ve) || !ok_addr(ve)) return 0;
    return ve;
}

std::uintptr_t render_view(std::uintptr_t base) {
    const std::uintptr_t ve = visual_engine(base);
    if (!ve) return 0;
    std::uintptr_t rv = 0;
    if (!rd(ve + Offsets::VisualEngine::RenderView, rv) || !ok_addr(rv)) return 0;
    return rv;
}

bool want_reverse(std::uintptr_t base) {
    const std::uintptr_t ve = visual_engine(base);
    if (!ve) return g.depth_rev;
    float m[16]{};
    if (!g_io.read_bytes(ve + Offsets::VisualEngine::ViewMatrix, m, sizeof(m))) return g.depth_rev;
    const float zl = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
    const float wl = std::sqrt(m[12] * m[12] + m[13] * m[13] + m[14] * m[14]);
    if (wl < 1e-4f) return g.depth_rev;
    return zl < wl * 0.5f;
}

bool find_d3d(std::uintptr_t base) {
    if (g.device && ok_addr(g.device) && g.ctx && ok_addr(g.ctx) && g.map.swap && ok_addr(g.map.swap)) return true;
    if (!device_offsets()) return false;
    const std::uintptr_t rv = render_view(base);
    if (!rv) return false;
    std::uintptr_t wrap = 0;
    if (!rd(rv + Offsets::RenderView::DeviceD3D11, wrap) || !ok_addr(wrap)) return false;
    std::uintptr_t vt = 0;
    if (!rd(wrap, vt) || vt != base + Offsets::DeviceD3D11Gfx::VTableRva) return false;
    std::uintptr_t dev = 0, ctx = 0, swap = 0, dc = 0, back = 0;
    if (!rd(wrap + Offsets::DeviceD3D11Gfx::DevicePtr, dev)) return false;
    if (!rd(wrap + Offsets::DeviceD3D11Gfx::ContextPtr, ctx)) return false;
    if (!rd(wrap + Offsets::DeviceD3D11Gfx::SwapChainPtr, swap)) return false;
    if (!rd(wrap + Offsets::DeviceD3D11Gfx::ContextObj, dc)) return false;
    if (!ok_addr(dev) || !ok_addr(ctx) || !ok_addr(swap) || !ok_addr(dc)) return false;
    if (!rd(dc + Offsets::DeviceContextD3D11::CtxPtr, back) || back != ctx) return false;
    g.device = dev;
    g.ctx = ctx;
    g.map.swap = swap;
    g.map.dc = dc;
    return true;
}

std::uintptr_t vt_fn(std::uintptr_t obj, int slot) {
    std::uintptr_t vt = 0;
    if (!rd(obj, vt) || !ok_addr(vt)) return 0;
    std::uintptr_t fn = 0;
    if (!rd(vt + (std::size_t)slot * 8, fn) || !ok_addr(fn)) return 0;
    return fn;
}

bool compile_ps(std::vector<std::uint8_t>& out) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    const HRESULT hr = D3DCompile(k_hlsl, sizeof(k_hlsl) - 1, nullptr, nullptr, nullptr, "ps_main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (FAILED(hr) || !blob) {
        if (err) err->Release();
        return false;
    }
    if (err) err->Release();
    const auto* p = (const std::uint8_t*)blob->GetBufferPointer();
    out.assign(p, p + blob->GetBufferSize());
    blob->Release();
    return !out.empty();
}

bool setup_meta() {
    if (!g.device || !g.state || !g.ctx || !g.map.dc) return false;
    std::vector<std::uint8_t> ps;
    if (!compile_ps(ps)) return false;
    remote_free(g.ps_dxbc);
    g.ps_dxbc = (std::uintptr_t)VirtualAllocEx(g_io.handle(), nullptr, ps.size() + 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g.ps_dxbc || !g_io.write_bytes(g.ps_dxbc, ps.data(), ps.size())) return false;
    g.ps_len = ps.size();
    if (!g.geoms)
        g.geoms = (std::uintptr_t)VirtualAllocEx(g_io.handle(), nullptr, (std::size_t)k_max_targets * sizeof(Target) * 2 + 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g.geoms) return false;
    RemoteState st{};
    if (!g_io.read_bytes(g.state, &st, sizeof(st))) return false;
    const bool kept = st.ps && st.dss && st.cb && st.blend;
    st.device = g.device;
    st.ctx = g.ctx;
    st.dc = g.map.dc;
    st.geoms = 0;
    st.ngeom = 0;
    st.fn_create_ps = vt_fn(g.device, k_slot_create_ps);
    st.fn_create_buf = vt_fn(g.device, k_slot_create_buf);
    st.fn_create_dss = vt_fn(g.device, k_slot_create_dss);
    st.fn_psset = vt_fn(g.ctx, k_slot_psset);
    st.fn_psget = vt_fn(g.ctx, k_slot_psget);
    st.fn_pscb = vt_fn(g.ctx, k_slot_pscb);
    st.fn_dssset = vt_fn(g.ctx, k_slot_dssset);
    st.fn_dssget = vt_fn(g.ctx, k_slot_dssget);
    st.fn_blendset = vt_fn(g.ctx, k_slot_blendset);
    st.fn_blendget = vt_fn(g.ctx, k_slot_blendget);
    st.fn_create_blend = vt_fn(g.device, k_slot_create_blend);
    st.fn_update = vt_fn(g.ctx, k_slot_update);
    st.fn_omset = vt_fn(g.ctx, k_slot_omset);
    st.fn_omget = vt_fn(g.ctx, k_slot_omget);
    if (!ok_addr((std::uintptr_t)st.fn_omset) || !ok_addr((std::uintptr_t)st.fn_omget)) return false;
    if (!ok_addr((std::uintptr_t)st.fn_create_ps) || !ok_addr((std::uintptr_t)st.fn_create_dss) ||
        !ok_addr((std::uintptr_t)st.fn_create_buf) || !ok_addr((std::uintptr_t)st.fn_psset) ||
        !ok_addr((std::uintptr_t)st.fn_psget) || !ok_addr((std::uintptr_t)st.fn_pscb) ||
        !ok_addr((std::uintptr_t)st.fn_dssset) || !ok_addr((std::uintptr_t)st.fn_dssget) ||
        !ok_addr((std::uintptr_t)st.fn_blendset) || !ok_addr((std::uintptr_t)st.fn_blendget) ||
        !ok_addr((std::uintptr_t)st.fn_create_blend) || !ok_addr((std::uintptr_t)st.fn_update))
        return false;
    st.busy = 0;
    st.cmd = 0;
    st.ready = kept && g.dss_rev == g.depth_rev ? 1u : 0u;
    if (!g_io.write_bytes(g.state, &st, sizeof(st))) return false;
    g.stage = st.ready ? 11 : (kept ? 2 : 0);
    return true;
}

void issue_cmd(std::uint32_t cmd, std::uintptr_t code, std::size_t len) {
    std::uint64_t z = 0;
    wr(g.state + offsetof(RemoteState, out_res), z);
    wr(g.state + offsetof(RemoteState, bytecode), code);
    wr<std::uint64_t>(g.state + offsetof(RemoteState, bytecode_len), (std::uint64_t)len);
    wr(g.state + offsetof(RemoteState, init_sys), z);
    wr(g.state + offsetof(RemoteState, cmd), cmd);
    g.cmd_wait = true;
}

void issue_desc(std::uint32_t cmd, const void* desc, std::size_t n) {
    g_io.write_bytes(g.state + 0x200, desc, n);
    issue_cmd(cmd, 0, 0);
}

std::uint64_t take_out() {
    std::uint32_t cmd = 0;
    if (!rd(g.state + offsetof(RemoteState, cmd), cmd)) return 0;
    if (cmd) return 0;
    g.cmd_wait = false;
    std::uint64_t out = 0;
    rd(g.state + offsetof(RemoteState, out_res), out);
    return out;
}

void store_res(std::uint64_t off, std::uint64_t v) {
    wr(g.state + off, v);
}

bool pump() {
    if (!g.state) return false;
    if (g.cmd_wait) {
        const std::uint64_t out = take_out();
        if (g.cmd_wait) return false;
        if (!out) {
            if (g.stage == 12) {
                // the spare depth state is optional, a refusal must not tear down what already draws
                g.dss_obj[g.depth_rev ? 0 : 1] = 1;
                g.stage = 11;
                return true;
            }
            if (g.stage == 13 || g.stage == 14) {
                g.hide_dss[g.stage == 14 ? 1 : 0] = 1;
                g.stage = 11;
                return true;
            }
            fail("create");
            g.stage = 0;
            return false;
        }
        if (g.stage == 1) { store_res(offsetof(RemoteState, ps), out); g.stage = 2; }
        else if (g.stage == 2) { store_res(offsetof(RemoteState, dss), out); g.dss_rev = g.depth_rev; g.dss_obj[g.depth_rev ? 1 : 0] = out; g.stage = 3; }
        else if (g.stage == 12) {
            // the depth state of the other direction, made in the background while the chams keep drawing
            g.dss_obj[g.depth_rev ? 0 : 1] = out;
            g.stage = 11;
        }
        else if (g.stage == 13 || g.stage == 14) {
            g.hide_dss[g.stage == 14 ? 1 : 0] = out;
            g.stage = 11;
        }
        else if (g.stage == 3) { store_res(offsetof(RemoteState, cb), out); g.stage = 4; }
        else if (g.stage == 4) {
            store_res(offsetof(RemoteState, blend), out);
            g.stage = 11;
            wr<std::uint32_t>(g.state + offsetof(RemoteState, ready), 1u);
        }
    }
    if (g.cmd_wait) return g.stage >= 11;
    if (g.stage == 11 && !g.dss_obj[g.depth_rev ? 0 : 1]) {
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable = TRUE;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        d.DepthFunc = g.depth_rev ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_GREATER_EQUAL;
        g.stage = 12;
        issue_desc(k_cmd_dss, &d, sizeof(d));
        return true;
    }
    if (g.stage == 11 && (!g.hide_dss[0] || !g.hide_dss[1])) {
        const bool rev = !g.hide_dss[1] && g.hide_dss[0];
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable = TRUE;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        // farther than what is already in the depth buffer: normal z is greater, reversed z is less
        d.DepthFunc = rev ? D3D11_COMPARISON_LESS : D3D11_COMPARISON_GREATER;
        g.stage = rev ? 14 : 13;
        issue_desc(k_cmd_dss, &d, sizeof(d));
        return true;
    }
    if (g.stage == 0) {
        g.stage = 1;
        issue_cmd(k_cmd_ps, g.ps_dxbc, g.ps_len);
        return false;
    }
    if (g.stage == 2) {
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable = TRUE;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        d.DepthFunc = g.depth_rev ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS_EQUAL;
        issue_desc(k_cmd_dss, &d, sizeof(d));
        return false;
    }
    if (g.stage == 3) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth = 48;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        issue_desc(k_cmd_buf, &d, sizeof(d));
        return false;
    }
    if (g.stage == 4) {
        D3D11_BLEND_DESC d{};
        auto& rt = d.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE;
        rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        issue_desc(k_cmd_blend, &d, sizeof(d));
        return false;
    }
    return g.stage >= 11;
}

bool is_vt(std::uint64_t obj, std::uintptr_t rva) {
    if (!rva || !ok_addr((std::uintptr_t)obj) || (obj & 7) || !g.module) return false;
    std::uint64_t vt = 0;
    if (!rd(obj, vt)) return false;
    return vt == g.module + rva;
}

std::uint64_t resolve_cluster(std::uint64_t node) {
    if (Offsets::FastClusterBinding::VTableRva && Offsets::FastClusterBinding::Owner && is_vt(node, Offsets::FastClusterBinding::VTableRva)) {
        std::uint64_t owner = 0;
        if (!rd(node + Offsets::FastClusterBinding::Owner, owner)) return 0;
        node = owner + Offsets::FastCluster::Subobject;
    }
    if (is_vt(node, Offsets::FastCluster::VTableRva)) node += Offsets::FastCluster::Subobject;
    return is_vt(node, Offsets::FastCluster::SubVTableRva) ? node : 0;
}

void collect_cluster(std::uint64_t cluster, std::vector<std::uint64_t>& out, int& nent) {
    if (nent >= k_ent_budget) return;
    const std::uint64_t base = cluster - Offsets::FastCluster::Subobject;
    std::uint64_t begin = 0, end = 0;
    if (!rd(base + Offsets::FastCluster::EntityBegin, begin) || !rd(base + Offsets::FastCluster::EntityEnd, end)) return;
    if (!ok_addr((std::uintptr_t)begin) || end <= begin || ((end - begin) & 7)) return;
    if ((end - begin) > (std::uint64_t)k_max_ents * 8ull) return;
    const int n = (int)((end - begin) / 8);
    nent += n;
    std::uint64_t ents[k_max_ents]{};
    if (!g_io.read_bytes(begin, ents, (std::size_t)n * 8)) return;
    for (int i = 0; i < n; ++i) {
        if (!ok_addr((std::uintptr_t)ents[i]) || (ents[i] & 7)) continue;
        std::uint64_t hdr[10]{};
        if (!g_io.read_bytes(ents[i], hdr, sizeof(hdr))) continue;
        if (hdr[0] != g.module + Offsets::FastClusterEntity::VTableRva) continue;
        if (!is_vt(hdr[Offsets::FastClusterEntity::MaterialPtr / 8], Offsets::GeometryD3D11::VTableRva)) continue;
        out.push_back(ents[i]);
    }
}

void collect_parts(std::vector<std::uint64_t>& dst, std::uint64_t model, int depth) {
    if (depth < 0 || !ok_addr(model)) return;
    std::uintptr_t kids = 0;
    if (!rd(model + Offsets::Instance::ChildrenStart, kids) || !ok_addr(kids)) return;
    std::uintptr_t start = 0, finish = 0;
    if (!rd(kids, start) || !rd(kids + Offsets::Instance::ChildrenEnd, finish)) return;
    if (!ok_addr(start) || finish <= start || (finish - start) > 0x100000) return;
    std::size_t n = (finish - start) / Offsets::Instance::ChildrenStride;
    if (n > 256) n = 256;
    for (std::size_t i = 0; i < n; ++i) {
        std::uintptr_t inst = 0;
        if (!rd(start + i * Offsets::Instance::ChildrenStride, inst) || !ok_addr(inst)) continue;
        std::uint64_t prim = 0;
        float sz[3]{};
        if (rd(inst + Offsets::BasePart::Primitive, prim) && ok_addr((std::uintptr_t)prim) &&
            g_io.read_bytes(prim + Offsets::Primitive::Size, sz, sizeof(sz)) &&
            sz[0] >= 0.05f && sz[0] <= 40.f && sz[1] >= 0.05f && sz[1] <= 40.f && sz[2] >= 0.05f && sz[2] <= 40.f)
            dst.push_back(inst);
        if (depth > 0) collect_parts(dst, inst, depth - 1);
    }
}

void team_of(std::uint64_t inst, std::uint64_t& team, int& color) {
    team = 0;
    color = 0;
    if (!inst || !rd(inst + Offsets::Player::Team, team) || !ok_addr((std::uintptr_t)team)) {
        team = 0;
        return;
    }
    rd(team + Offsets::Team::TeamColor, color);
}

bool same_team(std::uint64_t a_team, int a_color, std::uint64_t b_team, int b_color) {
    if (a_team && b_team == a_team) return true;
    if (a_color && b_color == a_color) return true;
    return false;
}

void mark_nodes(std::uint64_t player, std::vector<std::uint64_t>& seen) {
    std::uint64_t model = 0;
    if (!player || !rd(player + Offsets::Player::ModelInstance, model) || !ok_addr(model)) return;
    std::vector<std::uint64_t> parts;
    collect_parts(parts, model, 2);
    for (std::uint64_t inst : parts) {
        std::uint64_t node = 0;
        if (rd(inst + Offsets::BasePart::ClusterNode, node) && ok_addr((std::uintptr_t)node)) seen.push_back(node);
    }
}

void paint(Target& t, bool dead, int living_mode, float now_s, float dscale, float dbias) {
    const float* col = dead ? ui::native_death_col : ui::native_col;
    const float* glow = dead ? ui::native_death_outline_col : ui::native_outline_col;
    std::memcpy(t.color, col, sizeof(t.color));
    std::memcpy(t.glow, glow, sizeof(t.glow));
    unsigned mode = (unsigned)living_mode;
    if (dead) mode = (mode & ~255u) | (unsigned)(ui::native_death_style & 255) | 0x80000000u;
    std::memcpy(&t.mode, &mode, sizeof(t.mode));
    t.time = now_s;
    t.depth_scale = dscale;
    t.depth_bias = dbias;
}

void push_player_now(const cache::Player& p, std::vector<Target>& targets, std::vector<std::uint64_t>& seen, std::vector<std::uint64_t>& taken, int mode, float now_s, float dscale, float dbias, int& nent) {
    const bool dead = p.health <= 0.f && p.max_health > 0.f;
    if (dead && !ui::native_death) return;
    std::uint64_t model = 0;
    if (!p.instance || !rd(p.instance + Offsets::Player::ModelInstance, model) || !ok_addr(model)) return;
    std::vector<std::uint64_t> parts;
    collect_parts(parts, model, 2);
    for (std::uint64_t inst : parts) {
        std::uint64_t node = 0;
        if (!rd(inst + Offsets::BasePart::ClusterNode, node) || !ok_addr((std::uintptr_t)node)) continue;
        bool dup = false;
        for (std::uint64_t s : seen)
            if (s == node) { dup = true; break; }
        if (dup) continue;
        seen.push_back(node);
        const std::uint64_t cluster = resolve_cluster(node);
        if (!cluster) continue;
        std::vector<std::uint64_t> ents;
        collect_cluster(cluster, ents, nent);
        for (std::uint64_t q : ents) {
            if ((int)targets.size() >= k_max_targets) return;
            bool have = false;
            for (std::uint64_t t : taken)
                if (t == q) { have = true; break; }
            if (have) continue;
            taken.push_back(q);
            Target t{};
            t.entity = q;
            paint(t, dead, mode, now_s, dscale, dbias);
            targets.push_back(t);
        }
    }
}

// What was resolved for a player stays valid for a moment: a read that fails for one tick (the game is writing the
// part list, a cluster is rebuilt) must not take the player off the screen. The draw only compares the entity
// pointer, a stale one is never dereferenced. Dead players and players that are gone do not get the grace.
struct Kept {
    std::vector<Target> t;
    std::chrono::steady_clock::time_point at{};
};
std::unordered_map<std::uint64_t, Kept> g_kept;

void push_player(const cache::Player& p, std::vector<Target>& targets, std::vector<std::uint64_t>& seen, std::vector<std::uint64_t>& taken, int mode, float now_s, float dscale, float dbias, int& nent) {
    const std::size_t first = targets.size();
    push_player_now(p, targets, seen, taken, mode, now_s, dscale, dbias, nent);
    if (!p.instance) return;
    const auto now = std::chrono::steady_clock::now();
    Kept& k = g_kept[p.instance];
    if (targets.size() > first) {
        k.t.assign(targets.begin() + (std::ptrdiff_t)first, targets.end());
        k.at = now;
        return;
    }
    const bool dead = p.health <= 0.f && p.max_health > 0.f;
    if (k.t.empty() || now - k.at > std::chrono::milliseconds(600) || (dead && !ui::native_death)) return;
    for (Target t : k.t) {
        if ((int)targets.size() >= k_max_targets) return;
        bool have = false;
        for (std::uint64_t q : taken)
            if (q == t.entity) { have = true; break; }
        if (have) continue;
        taken.push_back(t.entity);
        paint(t, dead, mode, now_s, dscale, dbias);
        targets.push_back(t);
    }
}

void off_geoms() {
    wr<std::uint32_t>(g.state + offsetof(RemoteState, enabled), 0u);
    wr<std::uint32_t>(g.state + offsetof(RemoteState, ngeom), 0u);
    g.ntarget = 0;
}

void fill_geoms() {
    if (!g.state || !g.geoms || g.stage < 11) return;
    if (!ui::native_chams) {
        off_geoms();
        return;
    }
    const auto now_tp = std::chrono::steady_clock::now();
    for (auto it = g_kept.begin(); it != g_kept.end();) {
        if (now_tp - it->second.at > std::chrono::seconds(3)) it = g_kept.erase(it);
        else ++it;
    }
    // an empty list or a missing snapshot for a moment keeps the last list on screen
    const auto quiet = [&] { return now_tp - g.last_ok < std::chrono::milliseconds(400); };
    const auto snap = g_store ? g_store->read() : nullptr;
    if (!snap) {
        if (!quiet()) off_geoms();
        return;
    }
    int mode = ui::native_style;
    if (mode < 0) mode = 0;
    if (mode >= k_style_count) mode = k_style_count - 1;
    mode |= (((g.vw + 8) / 16) & 4095) << 8 | (((g.vh + 8) / 16) & 2047) << 20;
    // the split keeps the real depth so the depth test is the vischeck. the plain path still
    // pulls every pixel to the near plane, which is what draws a single color through walls
    const float dscale = ui::native_vis ? 1.f : 0.052f;
    const float dbias = ui::native_vis ? 0.f : (g.depth_rev ? 1.f - dscale : 0.f);
    static const auto t0 = std::chrono::steady_clock::now();
    const float now_s = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
    std::vector<Target> targets;
    std::vector<std::uint64_t> seen, taken;
    int nent = 0;
    std::uint64_t local_inst = snap->local_player.instance;
    std::uint64_t local_team = 0;
    int local_color = 0;
    if (ui::hide_team && local_inst) team_of(local_inst, local_team, local_color);
    if (local_inst) {
        if (ui::native_skip_local) mark_nodes(local_inst, seen);
        else push_player(snap->local_player, targets, seen, taken, mode, now_s, dscale, dbias, nent);
    }
    std::vector<const cache::Player*> others;
    for (const auto& p : snap->players) {
        if (!p.instance || p.local || p.instance == local_inst) continue;
        if (ui::hide_team) {
            std::uint64_t team = 0;
            int color = 0;
            team_of(p.instance, team, color);
            if (same_team(local_team, local_color, team, color)) {
                mark_nodes(p.instance, seen);
                continue;
            }
        }
        others.push_back(&p);
    }
    for (const cache::Player* p : others) push_player(*p, targets, seen, taken, mode, now_s, dscale, dbias, nent);
    if (targets.empty()) {
        if (quiet()) return;
        g.ntarget = 0;
        off_geoms();
        return;
    }
    g.ntarget = (int)targets.size();
    g.last_ok = now_tp;
    const std::uintptr_t dst = g.geoms + (std::size_t)g.slot * k_max_targets * sizeof(Target);
    if (!g_io.write_bytes(dst, targets.data(), targets.size() * sizeof(Target))) return;
    wr<std::uint64_t>(g.state + offsetof(RemoteState, geoms), dst);
    wr<std::uint32_t>(g.state + offsetof(RemoteState, ngeom), (std::uint32_t)targets.size());
    wr<std::uint32_t>(g.state + offsetof(RemoteState, enabled), 1u);
    g.slot ^= 1;
}

// The game's own value is kept the first time. While walls is on the byte is written again whenever it is not 0:
// the engine reloads its flags (dynamic flag refresh) and a value put back would hide players behind walls again.
void apply_occlusion(bool off) {
    const std::uintptr_t flag = Offsets::FFlag::RenderFastClusterOcclusionCulling;
    if (!flag || !g.module) return;
    const std::uintptr_t at = g.module + flag;
    if (off) {
        std::uint8_t cur = 0;
        if (!rd(at, cur)) return;
        if (!g.occl_off) {
            g.occl = cur;
            g.occl_off = true;
        }
        if (cur != 0) wr<std::uint8_t>(at, 0);
    } else if (g.occl_off) {
        wr<std::uint8_t>(at, g.occl);
        g.occl_off = false;
    }
}

bool install(std::uintptr_t base) {
    if (g.hooked) return true;
    const auto now = std::chrono::steady_clock::now();
    if (g_hold_fail && now - g_fail < std::chrono::milliseconds(800)) return false;
    if (!device_offsets()) {
        fail("DeviceD3D11Gfx");
        return false;
    }
    if (!Offsets::NativeChams::DrawWrapperRet || !Offsets::NativeChams::EntityDrawRet || !Offsets::NativeChams::WrapperRetStep) {
        fail("NativeChams");
        return false;
    }
    if (!g.state) g.state = (std::uintptr_t)VirtualAllocEx(g_io.handle(), nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g.state) {
        fail("alloc");
        return false;
    }
    if (!find_d3d(base)) {
        fail("no device");
        return false;
    }
    if (!setup_meta()) {
        fail("gpu meta");
        return false;
    }
    wr<std::uint64_t>(g.state + offsetof(RemoteState, ret_wrap), base + Offsets::NativeChams::DrawWrapperRet);
    wr<std::uint64_t>(g.state + offsetof(RemoteState, ret_ent), base + Offsets::NativeChams::EntityDrawRet);
    auto cr = create_stub(g.state);
    auto ip = interp_stub(g.state);
    auto dr = draw_thunk(g.state);
    auto ps = present_thunk(g.state, 0x10000, 0x20000);
    if (cr.empty() || ip.empty() || dr.empty() || ps.empty()) {
        fail("thunk");
        return false;
    }
    const auto align16 = [](std::size_t n) { return (n + 15u) & ~std::size_t(15); };
    const std::size_t nps = align16(ps.size());
    const std::size_t ncr = align16(cr.size());
    const std::size_t nip = align16(ip.size());
    const std::size_t ndr = align16(dr.size());
    const std::size_t nall = nps + ncr + nip + ndr;
    const std::uintptr_t cave = find_cave(g_io, nall);
    if (!cave) {
        fail("cave");
        return false;
    }
    g.cave = cave;
    g.cave_n = nall;
    g.map.present_thunk = cave;
    g.create_at = cave + nps;
    g.interp_at = cave + nps + ncr;
    g.map.draw_thunk = cave + nps + ncr + nip;
    if (!g.map.vt_mem) g.map.vt_mem = (std::uintptr_t)VirtualAllocEx(g_io.handle(), nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g.map.vt_mem) {
        fail("alloc vt");
        g.cave = 0;
        return false;
    }
    ps = present_thunk(g.state, g.create_at, g.interp_at);
    if (ps.size() > nps || !write_exec(g_io, g.create_at, cr.data(), cr.size()) || !write_exec(g_io, g.interp_at, ip.data(), ip.size()) || !write_exec(g_io, g.map.draw_thunk, dr.data(), dr.size()) || !write_exec(g_io, g.map.present_thunk, ps.data(), ps.size())) {
        fail("write stub");
        g.cave = 0;
        return false;
    }
    FlushInstructionCache(g_io.handle(), (void*)g.cave, nall);
    mark_cfg(g_io, g.map.present_thunk);
    mark_cfg(g_io, g.create_at);
    mark_cfg(g_io, g.interp_at);
    mark_cfg(g_io, g.map.draw_thunk);
    g.map.state = g.state;
    if (!hook_vt(g_io, g.map)) {
        fail("vt");
        unhook_vt(g_io, g.map);
        g.cave = 0;
        return false;
    }
    g.module = base;
    g.hooked = true;
    g_hold_fail = false;
    set_why(g.stage >= 11 ? "on" : "create");
    return true;
}

bool read_dims(std::uintptr_t base, int& w, int& h) {
    const std::uintptr_t ve = visual_engine(base);
    float d[2]{};
    if (!ve || !g_io.read_bytes(ve + Offsets::VisualEngine::Dimensions, d, sizeof(d))) return false;
    if (!(d[0] >= 16.f && d[0] <= 16384.f && d[1] >= 16.f && d[1] <= 16384.f)) return false;
    w = (int)(d[0] + 0.5f);
    h = (int)(d[1] + 0.5f);
    return true;
}

glow::Env glow_env(int w, int h) {
    return glow::Env{ &g_io, g.state, g.device, g.ctx, g.map.swap, w, h };
}

glow::Params glow_params() {
    glow::Params p{};
    std::memcpy(p.color, ui::native_outline_col, sizeof(p.color));
    p.size = ui::native_outline_size;
    p.strength = ui::native_outline_strength;
    p.power = ui::native_outline_power;
    std::memcpy(p.color2, ui::native_death_outline_col, sizeof(p.color2));
    p.size2 = ui::native_death_outline_size;
    p.strength2 = ui::native_death_outline_strength;
    p.power2 = ui::native_death_outline_power;
    return p;
}

bool outline_on() {
    if (!ui::native_outline) return false;
    int m = ui::native_style;
    if (m < 0 || m >= k_style_count) m = 0;
    return !ui::native_outline_by_style || k_styles[m].glow;
}

bool death_outline_on() {
    return ui::native_death && ui::native_death_outline;
}

void teardown() {
    glow::stop(glow_env(0, 0));
    if (g.state) wr<std::uint32_t>(g.state + offsetof(RemoteState, enabled), 0u);
    if (!g.hooked) return;
    apply_occlusion(false);
    unhook_vt(g_io, g.map);
    g.hooked = false;
    g.cave = 0;
}

void note() {
    if (!g.hooked) return;
    if (g.stage < 11) {
        set_why("create");
        return;
    }
    if (!Offsets::GeometryD3D11::VTableRva) {
        set_why("GeometryD3D11");
        return;
    }
    if ((ui::native_walls || ui::native_vis) && !Offsets::FFlag::RenderFastClusterOcclusionCulling) {
        set_why("FFlag");
        return;
    }
    if ((outline_on() || death_outline_on()) && !glow::ready()) {
        set_why(glow::status());
        return;
    }
    RemoteState st{};
    Ext ex{};
    if (g.ntarget > 0 && g_io.read_bytes(g.state, &st, sizeof(st)) && g_io.read_bytes(g.state + k_ext, &ex, sizeof(ex)) && st.entered > 240) {
        static std::uint32_t last_hits = 0;
        static std::uint32_t last_mask = 0;
        static auto t_hit = std::chrono::steady_clock::now();
        static auto t_mask = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        if (st.draws != last_hits) { last_hits = st.draws; t_hit = now; }
        if (ex.mask_draws != last_mask) { last_mask = ex.mask_draws; t_mask = now; }
        if (!st.chain) {
            set_why("no chain");
            return;
        }
        if (!st.draws) {
            set_why("no match");
            return;
        }
        if ((outline_on() || death_outline_on()) && now - t_hit < std::chrono::seconds(2) && now - t_mask > std::chrono::seconds(3)) {
            set_why("no mask");
            return;
        }
    }
    set_why("on");
}

void loop() {
    while (g_run.load(std::memory_order_relaxed)) {
        if (!g_io.attached()) g_io.attach(L"RobloxPlayerBeta.exe");
        const std::uintptr_t base = g_io.attached() ? g_io.module_base(L"RobloxPlayerBeta.exe") : 0;
        if (!base) {
            if (g.module || g.hooked) forget();
            if (g_io.attached()) g_io.detach();
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }
        if (g.module && g.module != base) forget();
        if (!ui::native_chams) {
            if (g.hooked) teardown();
            set_why("off");
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }
        const bool rev = want_reverse(base);
        if (!g.hooked) {
            g.depth_rev = rev;
            if (!install(base)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
        }
        if (g.stage >= 11 && g.depth_rev != rev) {
            // a flip has to hold for a few ticks (a torn read of the matrix is not a flip), then the pointer of the
            // depth state is switched, nothing is rebuilt and the chams never stop drawing
            if (++g.flip >= 4) {
                g.flip = 0;
                const std::uint64_t other = g.dss_obj[rev ? 1 : 0];
                g.depth_rev = rev;
                if (other > 1) {
                    store_res(offsetof(RemoteState, dss), other);
                    g.dss_rev = rev;
                } else {
                    g.stage = 2;
                    wr<std::uint32_t>(g.state + offsetof(RemoteState, ready), 0u);
                }
            }
        } else {
            g.flip = 0;
        }
        pump();
        int gw = 0, gh = 0;
        const bool dims = read_dims(base, gw, gh);
        if (dims) {
            g.vw = gw;
            g.vh = gh;
        }
        fill_geoms();
        std::uint64_t hide = 0;
        if (ui::native_vis && g.state) {
            const std::uint64_t h = g.hide_dss[g.depth_rev ? 1 : 0];
            if (h > 1) hide = h;
        }
        if (g.state) {
            wr(g.state + k_hide_dss, hide);
            if (hide) g_io.write_bytes(g.state + k_hide_col, ui::native_hide_col, sizeof(ui::native_hide_col));
        }
        // walls stays on for a while after the last target, the flag is not flipped by an empty tick.
        // the split needs the same thing: a fully covered player is otherwise never submitted
        if (g.ntarget > 0) g.walls_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        apply_occlusion((ui::native_walls || ui::native_vis) && std::chrono::steady_clock::now() < g.walls_until);
        const glow::Env genv = glow_env(dims ? gw : 0, dims ? gh : 0);
        const bool live_ol = outline_on() && dims && g.stage >= 11;
        const bool dead_ol = death_outline_on() && dims && g.stage >= 11;
        glow::Params gp = glow_params();
        if (!live_ol) {
            gp.size = 0.f;
            gp.strength = 0.f;
        }
        if (!dead_ol) {
            gp.size2 = 0.f;
            gp.strength2 = 0.f;
        }
        glow::set_flag(genv, k_flag_fill, ui::native_fill);
        glow::tick(genv, live_ol || dead_ol, gp);
        glow::set_flag(genv, k_flag_mask, live_ol && glow::ready());
        glow::set_flag(genv, k_flag_mask_dead, dead_ol && glow::ready());
        note();
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    teardown();
}

} // namespace

void start(cache::SnapshotStore& store) {
    if (g_run.exchange(true)) return;
    g_store = &store;
    g_thread = std::thread(loop);
}

void stop() {
    g_run.store(false);
    if (g_thread.joinable()) g_thread.join();
    g_store = nullptr;
    if (g_io.attached()) g_io.detach();
}

const char* why() {
    return g_why.load(std::memory_order_relaxed);
}

} // namespace cheat::chams::native
