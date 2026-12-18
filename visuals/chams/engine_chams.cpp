#include "engine_chams.h"

#include "../../cache/snapshot_store.h"
#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../ui/imgui_ui.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cheat::chams {
namespace {

memory::ProcessReader g_io;
cache::SnapshotStore* g_store = nullptr;
std::thread g_thread;
std::atomic<bool> g_run{ false };

struct LayerBackup {
    std::uint8_t fillmode = 0;
    std::uint32_t matflags = 0;
    std::uint32_t param = 0;
    std::uint32_t flags2 = 0;
    std::uint32_t color = 0;
};

std::mutex g_mtx;
std::unordered_map<std::uintptr_t, std::uint32_t> g_saved;
std::unordered_map<std::uintptr_t, std::uint8_t> g_alpha;
std::unordered_map<std::uintptr_t, LayerBackup> g_layers;
std::unordered_map<std::uintptr_t, std::vector<std::uintptr_t>> g_ent_layers;
std::unordered_map<std::uintptr_t, int> g_miss;
std::unordered_set<std::uintptr_t> g_local;
std::unordered_set<std::uintptr_t> g_self;
std::uintptr_t g_cursor = 0;
std::vector<float> g_anchors;
std::uintptr_t g_vt = 0;
int g_style = -1;

constexpr int k_style_max = 7;
constexpr float k_skip_r2 = 6.5f * 6.5f;

bool ok_ptr(std::uintptr_t p) {
    return p >= 0x10000 && p < 0x7FFFFFFEFFFFull;
}

bool writable(std::uintptr_t addr, std::size_t n) {
    if (!g_io.handle() || !ok_ptr(addr) || !n) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQueryEx(g_io.handle(), reinterpret_cast<void*>(addr), &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const std::uintptr_t end = addr + n;
    const std::uintptr_t region_end = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    if (end < addr || end > region_end) return false;
    const DWORD prot = mbi.Protect & 0xff;
    return prot == PAGE_READWRITE || prot == PAGE_WRITECOPY || prot == PAGE_EXECUTE_READWRITE || prot == PAGE_EXECUTE_WRITECOPY;
}

template <typename T>
bool rd(std::uintptr_t addr, T& out) {
    return g_io.read(addr, out);
}

template <typename T>
bool wr(std::uintptr_t addr, const T& v) {
    return g_io.write_bytes(addr, &v, sizeof(v));
}

bool ent_alive(std::uintptr_t ent) {
    std::uintptr_t vt = 0;
    if (!g_vt || !rd(ent, vt) || vt != g_vt) return false;
    return writable(ent + Offsets::FastClusterEntity::RenderQueueId, sizeof(std::uint32_t));
}

bool layer_alive(std::uintptr_t layer) {
    return writable(layer + Offsets::MaterialLayer::FillModeByte, 1) &&
        writable(layer + Offsets::MaterialLayer::ColorData, sizeof(std::uint32_t));
}

void drop_layers(std::uintptr_t ent) {
    auto lit = g_ent_layers.find(ent);
    if (lit == g_ent_layers.end()) return;
    for (std::uintptr_t layer : lit->second) g_layers.erase(layer);
    g_ent_layers.erase(lit);
}

void restore_layers(std::uintptr_t ent) {
    auto lit = g_ent_layers.find(ent);
    if (lit == g_ent_layers.end()) return;
    const bool alive = ent_alive(ent);
    for (std::uintptr_t layer : lit->second) {
        auto bit = g_layers.find(layer);
        if (bit == g_layers.end()) continue;
        if (alive && layer_alive(layer)) {
            const LayerBackup& b = bit->second;
            wr<std::uint8_t>(layer + Offsets::MaterialLayer::FillModeByte, b.fillmode);
            if (writable(layer + Offsets::MaterialLayer::MatFlags, 4))
                wr<std::uint32_t>(layer + Offsets::MaterialLayer::MatFlags, b.matflags);
            if (writable(layer + Offsets::MaterialLayer::Param, 4))
                wr<std::uint32_t>(layer + Offsets::MaterialLayer::Param, b.param);
            if (writable(layer + Offsets::MaterialLayer::Flags2, 4))
                wr<std::uint32_t>(layer + Offsets::MaterialLayer::Flags2, b.flags2);
            wr<std::uint32_t>(layer + Offsets::MaterialLayer::ColorData, b.color);
        }
        g_layers.erase(bit);
    }
    g_ent_layers.erase(lit);
}

void restore_all() {
    std::unordered_map<std::uintptr_t, std::uint32_t> saved;
    std::unordered_map<std::uintptr_t, std::uint8_t> alpha;
    std::unordered_map<std::uintptr_t, std::vector<std::uintptr_t>> ent_layers;
    std::unordered_map<std::uintptr_t, LayerBackup> layers;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        saved.swap(g_saved);
        alpha.swap(g_alpha);
        ent_layers.swap(g_ent_layers);
        layers.swap(g_layers);
        g_miss.clear();
        g_style = -1;
    }
    for (const auto& it : saved) {
        const std::uintptr_t ent = it.first;
        if (!ent_alive(ent)) continue;
        wr<std::uint32_t>(ent + Offsets::FastClusterEntity::RenderQueueId, it.second);
        auto ait = alpha.find(ent);
        if (ait != alpha.end() && writable(ent + Offsets::FastClusterEntity::AlphaByte, 1))
            wr<std::uint8_t>(ent + Offsets::FastClusterEntity::AlphaByte, ait->second);
        auto lit = ent_layers.find(ent);
        if (lit == ent_layers.end()) continue;
        for (std::uintptr_t layer : lit->second) {
            auto bit = layers.find(layer);
            if (bit == layers.end() || !layer_alive(layer)) continue;
            const LayerBackup& b = bit->second;
            wr<std::uint8_t>(layer + Offsets::MaterialLayer::FillModeByte, b.fillmode);
            if (writable(layer + Offsets::MaterialLayer::MatFlags, 4))
                wr<std::uint32_t>(layer + Offsets::MaterialLayer::MatFlags, b.matflags);
            if (writable(layer + Offsets::MaterialLayer::Param, 4))
                wr<std::uint32_t>(layer + Offsets::MaterialLayer::Param, b.param);
            if (writable(layer + Offsets::MaterialLayer::Flags2, 4))
                wr<std::uint32_t>(layer + Offsets::MaterialLayer::Flags2, b.flags2);
            wr<std::uint32_t>(layer + Offsets::MaterialLayer::ColorData, b.color);
        }
    }
}

void restore_one(std::uintptr_t ent) {
    if (!ent_alive(ent)) {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_saved.erase(ent);
        g_alpha.erase(ent);
        drop_layers(ent);
        return;
    }
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_saved.find(ent);
    if (it != g_saved.end()) {
        wr<std::uint32_t>(ent + Offsets::FastClusterEntity::RenderQueueId, it->second);
        g_saved.erase(it);
    }
    auto ait = g_alpha.find(ent);
    if (ait != g_alpha.end()) {
        if (writable(ent + Offsets::FastClusterEntity::AlphaByte, 1))
            wr<std::uint8_t>(ent + Offsets::FastClusterEntity::AlphaByte, ait->second);
        g_alpha.erase(ait);
    }
    restore_layers(ent);
}

bool pool_base(std::uintptr_t ent, std::uintptr_t& base) {
    namespace FC = Offsets::FastClusterEntity;
    std::uintptr_t ctx = 0;
    if (!rd(ent + FC::ContextPtr, ctx) || !ok_ptr(ctx)) return false;
    std::uintptr_t pool = 0;
    if (!rd(ctx + FC::Context::PrimitivePoolPtr, pool) || !ok_ptr(pool)) return false;
    return rd(pool + FC::PrimitivePool::ArrayBase, base) && ok_ptr(base);
}

void team_of(std::uint64_t inst, std::uint64_t& team, int& color) {
    team = 0;
    color = 0;
    if (!inst || !rd(inst + Offsets::Player::Team, team) || !ok_ptr(team)) {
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

void push_xyz(std::vector<float>& dst, float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    dst.push_back(x);
    dst.push_back(y);
    dst.push_back(z);
}

void push_prim(std::vector<float>& dst, std::uint64_t prim) {
    if (!ok_ptr(prim)) return;
    float p[3]{};
    if (!g_io.read_bytes(prim + Offsets::Primitive::Position, p, sizeof(p))) return;
    push_xyz(dst, p[0], p[1], p[2]);
}

void push_parts(const cache::Player& player, std::vector<float>& dst) {
    push_prim(dst, player.root);
    for (const auto& part : player.parts) push_prim(dst, part.primitive);
}

void collect_insts(std::vector<std::uint64_t>& dst, std::uint64_t model, int depth) {
    if (depth < 0 || !ok_ptr(model)) return;
    std::uintptr_t kids = 0;
    if (!rd(model + Offsets::Instance::ChildrenStart, kids) || !ok_ptr(kids)) return;
    std::uintptr_t start = 0;
    std::uintptr_t finish = 0;
    if (!rd(kids, start) || !rd(kids + Offsets::Instance::ChildrenEnd, finish)) return;
    if (!ok_ptr(start) || finish <= start || (finish - start) > 0x100000) return;
    std::size_t n = (finish - start) / Offsets::Instance::ChildrenStride;
    if (n > 256) n = 256;
    for (std::size_t i = 0; i < n; ++i) {
        std::uintptr_t inst = 0;
        if (!rd(start + i * Offsets::Instance::ChildrenStride, inst) || !ok_ptr(inst)) continue;
        std::uint64_t prim = 0;
        float sz[3]{};
        if (rd(inst + Offsets::BasePart::Primitive, prim) && ok_ptr(prim)
            && g_io.read_bytes(prim + Offsets::Primitive::Size, sz, sizeof(sz))
            && sz[0] >= 0.05f && sz[0] <= 40.f && sz[1] >= 0.05f && sz[1] <= 40.f && sz[2] >= 0.05f && sz[2] <= 40.f)
            dst.push_back(inst);
        if (depth > 0) collect_insts(dst, inst, depth - 1);
    }
}

void take_cluster(std::uint64_t cluster, const std::vector<std::uint64_t>& mine) {
    namespace FC = Offsets::FastCluster;
    if (!g_vt) return;
    std::uint64_t cvt = 0;
    if (!rd(cluster, cvt)) return;
    const std::uint64_t mod = g_vt - Offsets::FastClusterEntity::VTableRva;
    if (cvt != mod + FC::VTableRva) return;
    std::uint64_t begin = 0;
    std::uint64_t endp = 0;
    if (!rd(cluster + FC::BoundBegin, begin) || !ok_ptr(begin)) return;
    if (!rd(cluster + FC::BoundEnd, endp) || endp < begin) return;
    std::size_t n = (endp - begin) / FC::BoundStride;
    if (n == 0 || n > 256) return;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t part = 0;
        if (!rd(begin + i * FC::BoundStride, part) || !ok_ptr(part)) continue;
        bool own = false;
        for (std::uint64_t m : mine) if (m == part) { own = true; break; }
        if (!own) return;
    }
    if (!rd(cluster + FC::EntityBegin, begin) || !ok_ptr(begin)) return;
    if (!rd(cluster + FC::EntityEnd, endp) || endp < begin) return;
    n = (endp - begin) / 8;
    if (n == 0 || n > 128) return;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t ent = 0;
        std::uint64_t vt = 0;
        if (!rd(begin + i * 8, ent) || !ok_ptr(ent)) continue;
        if (!rd(ent, vt) || vt != g_vt) continue;
        g_self.insert(ent);
    }
}

void fill_anchors() {
    g_anchors.clear();
    g_self.clear();
    if (!g_store) return;
    const auto snap = g_store->read();
    if (!snap) return;
    std::uint64_t local_inst = snap->local_player.instance;
    if (!local_inst) {
        for (const auto& p : snap->players)
            if (p.local) { local_inst = p.instance; break; }
    }
    std::uint64_t model = 0;
    if (local_inst && rd(local_inst + Offsets::Player::ModelInstance, model) && ok_ptr(model)) {
        std::vector<std::uint64_t> parts;
        collect_insts(parts, model, 2);
        namespace FC = Offsets::FastCluster;
        const std::uint64_t mod = g_vt ? g_vt - Offsets::FastClusterEntity::VTableRva : 0;
        for (std::uint64_t inst : parts) {
            std::uint64_t node = 0;
            std::uint64_t vt = 0;
            if (!rd(inst + Offsets::BasePart::ClusterNode, node) || !ok_ptr(node)) continue;
            if (!rd(node, vt)) continue;
            if (vt == g_vt) {
                g_self.insert(node);
                continue;
            }
            std::uint64_t cluster = node;
            if (vt == mod + FC::SubVTableRva) cluster = node - FC::Subobject;
            else if (vt != mod + FC::VTableRva) continue;
            take_cluster(cluster, parts);
        }
    }
    if (!ui::hide_team || !local_inst) return;
    std::uint64_t local_team = 0;
    int local_color = 0;
    team_of(local_inst, local_team, local_color);
    for (const auto& p : snap->players) {
        if (p.local || p.instance == local_inst) continue;
        std::uint64_t team = 0;
        int color = 0;
        team_of(p.instance, team, color);
        if (same_team(local_team, local_color, team, color)) push_parts(p, g_anchors);
    }
}

bool near_pts(const std::vector<float>& pts, float x, float y, float z, float r2) {
    for (std::size_t i = 0; i + 2 < pts.size(); i += 3) {
        const float dx = x - pts[i];
        const float dy = y - pts[i + 1];
        const float dz = z - pts[i + 2];
        if (dx * dx + dy * dy + dz * dz <= r2) return true;
    }
    return false;
}

bool is_self(std::uintptr_t ent) {
    return g_self.find(ent) != g_self.end();
}

bool skip_ent(std::uintptr_t ent) {
    if (g_local.find(ent) != g_local.end()) return true;
    if (ui::chams_skip_local && is_self(ent)) {
        g_local.insert(ent);
        return true;
    }
    if (g_anchors.empty()) return false;
    namespace FC = Offsets::FastClusterEntity;
    std::uintptr_t begin = 0;
    std::uintptr_t endp = 0;
    if (!rd(ent + FC::PrimitiveIndexArrayPtr, begin) || !ok_ptr(begin)) return false;
    if (!rd(ent + FC::PrimitiveIndexArrayEnd, endp) || endp < begin) return false;
    const std::size_t n = (endp - begin) / 4;
    if (n == 0 || n > 128) return false;
    std::uintptr_t base = 0;
    if (!pool_base(ent, base)) return false;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint32_t idx = 0;
        if (!rd(begin + i * 4, idx) || idx > 1000000u) continue;
        float m[12]{};
        if (!g_io.read_bytes(base + FC::PrimitiveRecord::Stride * static_cast<std::uintptr_t>(idx), m, sizeof(m))) continue;
        if (!near_pts(g_anchors, m[9], m[10], m[11], k_skip_r2)) continue;
        g_local.insert(ent);
        return true;
    }
    return false;
}

std::uint32_t color_param(int idx) {
    if (idx < 0) idx = 0;
    if (idx > 6) idx = 6;
    return static_cast<std::uint32_t>(idx + 1);
}

int nearest_color(const float* c) {
    static const float tab[7][3] = {
        { 1.f, 0.f, 0.f },
        { 0.f, 1.f, 0.f },
        { 1.f, 0.50f, 0.f },
        { 0.f, 0.50f, 1.f },
        { 1.f, 0.f, 1.f },
        { 0.f, 1.f, 1.f },
        { 1.f, 1.f, 1.f },
    };
    float best = 1.0e30f;
    int bi = 6;
    for (int i = 0; i < 7; ++i) {
        const float dr = c[0] - tab[i][0];
        const float dg = c[1] - tab[i][1];
        const float db = c[2] - tab[i][2];
        const float d = dr * dr + dg * dg + db * db;
        if (d < best) { best = d; bi = i; }
    }
    return bi;
}

std::uint32_t style_queue(int style) {
    namespace RQ = Offsets::RenderQueue;
    if (style == 4) return RQ::Glass;
    if (style == 5) return RQ::GlassTint;
    if (style == 6) return RQ::Transparent;
    if (style == 7) return RQ::OnTopWithDepth;
    return RQ::AlwaysOnTop;
}

void apply_layers(std::uintptr_t ent, std::uint8_t fill, std::uint32_t param, std::uint32_t flags2, std::uint32_t color) {
    if (!ent_alive(ent)) return;
    std::uintptr_t arr = 0;
    if (!rd(ent + Offsets::FastClusterEntity::TechniqueArrayPtr, arr) || !ok_ptr(arr)) return;
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    if (!rd(arr + Offsets::TechniqueArray::BeginOffset, begin) || !ok_ptr(begin)) return;
    if (!rd(arr + Offsets::TechniqueArray::EndOffset, end) || end <= begin) return;
    const std::size_t bytes = static_cast<std::size_t>(end - begin);
    if (bytes > 64ull * 1024ull) return;
    const std::size_t count = bytes / Offsets::MaterialLayer::Stride;
    if (count == 0 || count > 256) return;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uintptr_t layer = begin + i * Offsets::MaterialLayer::Stride;
        if (!layer_alive(layer)) continue;
        {
            std::lock_guard<std::mutex> lk(g_mtx);
            if (!g_layers.count(layer)) {
                LayerBackup b{};
                rd(layer + Offsets::MaterialLayer::FillModeByte, b.fillmode);
                rd(layer + Offsets::MaterialLayer::MatFlags, b.matflags);
                rd(layer + Offsets::MaterialLayer::Param, b.param);
                rd(layer + Offsets::MaterialLayer::Flags2, b.flags2);
                rd(layer + Offsets::MaterialLayer::ColorData, b.color);
                g_layers[layer] = b;
                g_ent_layers[ent].push_back(layer);
            }
        }
        wr<std::uint8_t>(layer + Offsets::MaterialLayer::FillModeByte, fill);
        if (writable(layer + Offsets::MaterialLayer::MatFlags, 4))
            wr<std::uint32_t>(layer + Offsets::MaterialLayer::MatFlags, 0);
        if (writable(layer + Offsets::MaterialLayer::Param, 4))
            wr<std::uint32_t>(layer + Offsets::MaterialLayer::Param, param);
        if (writable(layer + Offsets::MaterialLayer::Flags2, 4))
            wr<std::uint32_t>(layer + Offsets::MaterialLayer::Flags2, flags2);
        wr<std::uint32_t>(layer + Offsets::MaterialLayer::ColorData, color);
    }
}

bool apply_style_layers(std::uintptr_t ent, int style) {
    const float* pc = ui::engine_col;
    const int drop = ui::engine_color_idx;
    if (style == 1) {
        apply_layers(ent, 0, color_param(nearest_color(pc)), 0u, 0xFFFFFFFFu);
        return true;
    }
    if (style == 2) {
        apply_layers(ent, 1, color_param(nearest_color(pc)), 0u, 0xFFFFFFFFu);
        return true;
    }
    if (style == 3) {
        apply_layers(ent, 1, color_param(drop), 7u, 0xFFFFFFFFu);
        return true;
    }
    if (style == 4) {
        apply_layers(ent, 0, color_param(drop), 15u, 0xFFFFFFFFu);
        return true;
    }
    if (style == 5 || style == 6) {
        apply_layers(ent, 0, color_param(nearest_color(pc)), 0u, 0xFFFFFFFFu);
        return true;
    }
    if (style == 7) {
        apply_layers(ent, 0, color_param(6), 0u, 0xFFFFFFFFu);
        return true;
    }
    return false;
}

void drop_dead(std::uintptr_t ent) {
    g_saved.erase(ent);
    g_alpha.erase(ent);
    drop_layers(ent);
    g_miss.erase(ent);
}

void apply_entity(std::uintptr_t ent) {
    std::uintptr_t vt = 0;
    if (!g_vt || !rd(ent, vt) || vt != g_vt) return;
    const std::uintptr_t rq = ent + Offsets::FastClusterEntity::RenderQueueId;
    const std::uintptr_t ap = ent + Offsets::FastClusterEntity::AlphaByte;
    if (!writable(rq, sizeof(std::uint32_t))) return;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        if (!g_saved.count(ent)) {
            std::uint32_t id = 0;
            std::uint8_t a = 0;
            rd(rq, id);
            rd(ap, a);
            int st = ui::engine_style;
            if (st < 0) st = 0;
            if (st > k_style_max) st = k_style_max;
            if (id == style_queue(st)) id = Offsets::RenderQueue::Opaque;
            g_saved[ent] = id;
            g_alpha[ent] = a;
        }
    }
    int style = ui::engine_style;
    if (style < 0) style = 0;
    if (style > k_style_max) style = k_style_max;
    const std::uint32_t styled = style_queue(style);
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        auto it = g_saved.find(ent);
        if (it != g_saved.end() && it->second == styled)
            it->second = Offsets::RenderQueue::Opaque;
    }
    wr<std::uint32_t>(rq, styled);
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        auto ait = g_alpha.find(ent);
        if (ait != g_alpha.end() && writable(ap, 1))
            wr<std::uint8_t>(ap, ait->second);
    }
    if (apply_style_layers(ent, style)) return;
    std::lock_guard<std::mutex> lk(g_mtx);
    if (g_ent_layers.count(ent)) restore_layers(ent);
}

void refresh_known() {
    int style = ui::engine_style;
    if (style < 0) style = 0;
    if (style > k_style_max) style = k_style_max;
    std::vector<std::uintptr_t> ents;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        ents.reserve(g_saved.size());
        for (const auto& it : g_saved) ents.push_back(it.first);
    }
    const bool had_layers = g_style >= 1 && g_style <= 7;
    const bool want_layers = style >= 1 && style <= 7;
    if (had_layers && !want_layers) {
        for (std::uintptr_t ent : ents) {
            if (!ent_alive(ent)) continue;
            std::lock_guard<std::mutex> lk(g_mtx);
            restore_layers(ent);
        }
    }
    fill_anchors();
    g_local.clear();
    for (std::uintptr_t ent : ents) {
        std::uintptr_t vt = 0;
        if (!rd(ent, vt) || vt != g_vt) {
            std::lock_guard<std::mutex> lk(g_mtx);
            int& n = g_miss[ent];
            ++n;
            if (n >= 25) {
                g_local.erase(ent);
                drop_dead(ent);
            }
            continue;
        }
        {
            std::lock_guard<std::mutex> lk(g_mtx);
            g_miss[ent] = 0;
        }
        if (skip_ent(ent)) {
            restore_one(ent);
            continue;
        }
        apply_entity(ent);
    }
    g_style = style;
}

void paint_cluster(std::uint64_t cluster) {
    namespace FC = Offsets::FastCluster;
    std::uint64_t begin = 0;
    std::uint64_t endp = 0;
    if (!rd(cluster + FC::EntityBegin, begin) || !ok_ptr(begin)) return;
    if (!rd(cluster + FC::EntityEnd, endp) || endp < begin) return;
    std::size_t n = (endp - begin) / 8;
    if (n == 0 || n > 128) return;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t ent = 0;
        if (!rd(begin + i * 8, ent) || !ok_ptr(ent)) continue;
        std::uint64_t vt = 0;
        if (!rd(ent, vt) || vt != g_vt) continue;
        if (skip_ent(ent)) restore_one(ent);
        else apply_entity(ent);
    }
}

void paint_part(std::uint64_t inst) {
    namespace FC = Offsets::FastCluster;
    std::uint64_t node = 0;
    if (!rd(inst + Offsets::BasePart::ClusterNode, node) || !ok_ptr(node) || !g_vt) return;
    std::uint64_t vt = 0;
    if (!rd(node, vt)) return;
    const std::uint64_t mod = g_vt - Offsets::FastClusterEntity::VTableRva;
    if (vt == g_vt) {
        if (skip_ent(node)) restore_one(node);
        else apply_entity(node);
        return;
    }
    std::uint64_t cluster = node;
    if (vt == mod + FC::SubVTableRva) cluster = node - FC::Subobject;
    else if (vt != mod + FC::VTableRva) return;
    std::uint64_t cvt = 0;
    if (!rd(cluster, cvt) || cvt != mod + FC::VTableRva) return;
    paint_cluster(cluster);
}

void paint_model(std::uint64_t model) {
    std::vector<std::uint64_t> parts;
    collect_insts(parts, model, 1);
    for (std::uint64_t inst : parts) paint_part(inst);
}

void paint_players() {
    if (!g_store || !g_vt) return;
    const auto snap = g_store->read();
    if (!snap) return;
    std::uint64_t local_inst = snap->local_player.instance;
    std::uint64_t local_model = 0;
    if (local_inst) rd(local_inst + Offsets::Player::ModelInstance, local_model);
    if (ok_ptr(local_model)) paint_model(local_model);
    for (const auto& p : snap->players) {
        if (!p.instance || p.instance == local_inst || p.local) continue;
        std::uint64_t model = 0;
        if (!rd(p.instance + Offsets::Player::ModelInstance, model) || !ok_ptr(model) || model == local_model) continue;
        paint_model(model);
    }
}

void scan_once(std::uintptr_t vt) {
    HANDLE proc = g_io.handle();
    if (!proc) return;
    g_local.clear();
    g_vt = vt;
    fill_anchors();
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const std::uintptr_t max_va = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    const std::uintptr_t min_va = reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress);
    if (g_cursor < min_va || g_cursor >= max_va) g_cursor = min_va;
    static std::vector<std::uint8_t> buf;
    MEMORY_BASIC_INFORMATION mbi{};
    int regions = 0;
    std::size_t bytes = 0;
    while (g_run.load(std::memory_order_relaxed) && g_cursor < max_va && regions < 32 && bytes < 8ull * 1024ull * 1024ull) {
        if (VirtualQueryEx(proc, reinterpret_cast<void*>(g_cursor), &mbi, sizeof(mbi)) == 0) break;
        const DWORD prot = mbi.Protect & 0xff;
        const bool readable = prot == PAGE_READWRITE || prot == PAGE_EXECUTE_READWRITE || prot == PAGE_WRITECOPY || prot == PAGE_EXECUTE_WRITECOPY;
        const bool region_ok = mbi.State == MEM_COMMIT && mbi.Type != MEM_IMAGE && readable;
        const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const std::uintptr_t next = base + mbi.RegionSize;
        if (region_ok && mbi.RegionSize > 0 && mbi.RegionSize <= 512ull * 1024ull * 1024ull) {
            const SIZE_T sz = mbi.RegionSize;
            SIZE_T off = g_cursor > base ? g_cursor - base : 0;
            if (off > sz) off = sz;
            const SIZE_T chunk = (sz - off) > 8ull * 1024ull * 1024ull ? 8ull * 1024ull * 1024ull : (sz - off);
            if (chunk >= 16) {
                if (buf.size() < chunk) buf.resize(chunk);
                SIZE_T got = 0;
                if (ReadProcessMemory(proc, reinterpret_cast<void*>(base + off), buf.data(), chunk, &got) && got >= 16) {
                    bytes += got;
                    for (SIZE_T i = 0; i + 16 <= got; i += 8) {
                        if (*reinterpret_cast<const std::uintptr_t*>(buf.data() + i) != vt) continue;
                        const std::uintptr_t node = *reinterpret_cast<const std::uintptr_t*>(buf.data() + i + 8);
                        if (!ok_ptr(node)) continue;
                        const std::uintptr_t ent = base + off + i;
                        if (skip_ent(ent)) {
                            restore_one(ent);
                            continue;
                        }
                        apply_entity(ent);
                    }
                }
            }
            ++regions;
            if (off + chunk < sz) {
                g_cursor = base + off + chunk;
                continue;
            }
        } else {
            ++regions;
        }
        if (next <= g_cursor) break;
        g_cursor = next;
    }
    if (g_cursor >= max_va) g_cursor = min_va;
}

void loop() {
    bool was_on = false;
    while (g_run.load(std::memory_order_relaxed)) {
        if (!g_io.attached()) g_io.attach(L"RobloxPlayerBeta.exe");
        const std::uintptr_t base = g_io.attached() ? g_io.module_base(L"RobloxPlayerBeta.exe") : 0;
        const bool on = ui::engine_chams && base != 0;
        if (ui::engine_chams && !base && was_on) {
            restore_all();
            g_local.clear();
            was_on = false;
            g_io.detach();
        }
        if (on) {
            if (!was_on) {
                std::lock_guard<std::mutex> lk(g_mtx);
                g_saved.clear();
                g_alpha.clear();
                g_layers.clear();
                g_ent_layers.clear();
                g_miss.clear();
                g_local.clear();
                g_self.clear();
                g_cursor = 0;
                g_style = -1;
                was_on = true;
            }
            g_vt = base + Offsets::FastClusterEntity::VTableRva;
            refresh_known();
            paint_players();
            scan_once(g_vt);
        } else if (was_on) {
            restore_all();
            g_local.clear();
            g_self.clear();
            g_cursor = 0;
            was_on = false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(on ? 15 : 200));
    }
    if (was_on) restore_all();
    g_local.clear();
}

}

void start(cache::SnapshotStore& store) {
    if (g_run.exchange(true)) return;
    g_store = &store;
    g_thread = std::thread(loop);
}

void stop() {
    g_run.store(false);
    if (g_thread.joinable()) g_thread.join();
    g_store = nullptr;
}

}
