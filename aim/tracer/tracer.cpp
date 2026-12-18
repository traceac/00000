#include "tracer.h"
#include "../../cache/snapshot.h"
#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../ui/imgui_ui.h"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::tracer {
namespace {

using Clock = std::chrono::steady_clock;

struct Shot {
    float a[3];
    float b[3];
    float life;
    float seed;
    Clock::time_point at;
};

struct PartInfo {
    float rot[9];
    float pos[3];
    float size[3];
};

std::mutex g_mx;
std::vector<Shot> g_shots;
const char* g_origin = "none";
std::uint32_t g_rng = 0x9E3779B9u;

float next_seed() {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (float)(g_rng & 0xFFFFFFu) / 16777216.f;
}

bool ok_addr(std::uint64_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

bool rstring(memory::ProcessReader& io, std::uint64_t obj, std::string& out) {
    out.clear();
    if (!ok_addr(obj)) return false;
    std::uint64_t len = 0, cap = 0;
    if (!io.read(obj + 0x10, len) || !io.read(obj + 0x18, cap)) return false;
    if (len == 0 || len > 256) return false;
    std::uint64_t text = obj;
    if (cap >= 16 || len >= 16) {
        if (!io.read(obj, text) || !ok_addr(text)) return false;
    }
    out.resize((std::size_t)len);
    if (!io.read_bytes(text, out.data(), (std::size_t)len)) {
        out.clear();
        return false;
    }
    return true;
}

bool name_of(memory::ProcessReader& io, std::uint64_t inst, std::string& out) {
    std::uint64_t box = 0;
    if (!io.read(inst + Offsets::Instance::NameContainer, box) || !ok_addr(box)) return false;
    return rstring(io, box + Offsets::Instance::Name, out);
}

bool class_of(memory::ProcessReader& io, std::uint64_t inst, std::string& out) {
    std::uint64_t desc = 0, text = 0;
    if (!io.read(inst + Offsets::Instance::ClassDescriptor, desc) || !ok_addr(desc)) return false;
    if (!io.read(desc + Offsets::Instance::ClassName, text) || !ok_addr(text)) return false;
    return rstring(io, text, out);
}

void kids_of(memory::ProcessReader& io, std::uint64_t parent, std::vector<std::uint64_t>& out) {
    out.clear();
    std::uint64_t box = 0, start = 0, finish = 0;
    if (!io.read(parent + Offsets::Instance::ChildrenStart, box) || !ok_addr(box)) return;
    if (!io.read(box, start) || !io.read(box + Offsets::Instance::ChildrenEnd, finish)) return;
    if (!ok_addr(start) || finish <= start || (finish - start) > 0x100000) return;
    std::size_t n = (std::size_t)((finish - start) / Offsets::Instance::ChildrenStride);
    if (n > 256) n = 256;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t c = 0;
        if (io.read(start + i * Offsets::Instance::ChildrenStride, c) && ok_addr(c)) out.push_back(c);
    }
}

bool part_info(memory::ProcessReader& io, std::uint64_t inst, PartInfo& p) {
    std::uint64_t prim = 0;
    if (!io.read(inst + Offsets::BasePart::Primitive, prim) || !ok_addr(prim)) return false;
    float cf[12]{};
    if (!io.read_bytes(prim + Offsets::Primitive::Rotation, cf, sizeof(cf))) return false;
    if (!io.read_bytes(prim + Offsets::Primitive::Size, p.size, sizeof(p.size))) return false;
    if (!(p.size[0] >= 0.05f && p.size[0] <= 40.f && p.size[1] >= 0.05f && p.size[1] <= 40.f && p.size[2] >= 0.05f && p.size[2] <= 40.f)) return false;
    std::memcpy(p.rot, cf, sizeof(p.rot));
    std::memcpy(p.pos, cf + 9, sizeof(p.pos));
    for (float v : cf)
        if (!(v > -1.0e6f && v < 1.0e6f)) return false;
    return true;
}

// distance from the center of a part to its surface along a direction
float reach(const PartInfo& p, const float (&d)[3]) {
    float e = 0.f;
    for (int i = 0; i < 3; ++i) {
        const float dot = p.rot[i] * d[0] + p.rot[3 + i] * d[1] + p.rot[6 + i] * d[2];
        e += std::fabs(dot) * p.size[i] * 0.5f;
    }
    return e;
}

void tool_parts(memory::ProcessReader& io, std::uint64_t node, std::vector<PartInfo>& out, int& handle, int depth) {
    std::vector<std::uint64_t> k;
    kids_of(io, node, k);
    for (std::uint64_t c : k) {
        PartInfo p{};
        if (part_info(io, c, p)) {
            std::string nm;
            if (handle < 0 && name_of(io, c, nm) && nm == "Handle") handle = (int)out.size();
            out.push_back(p);
        }
        if (depth > 0) tool_parts(io, c, out, handle, depth - 1);
    }
}

struct Gun {
    std::vector<PartInfo> parts;
    int handle = -1;
};

// the barrel is the part farthest from the grip, the muzzle is its far end along the axis from the grip to it
bool muzzle_of(const Gun& gun, float (&out)[3]) {
    if (gun.parts.empty()) return false;
    const PartInfo& ref = gun.parts[gun.handle >= 0 ? (std::size_t)gun.handle : 0];
    const PartInfo* far_part = nullptr;
    float far_d = 0.f;
    for (const PartInfo& p : gun.parts) {
        const float dx = p.pos[0] - ref.pos[0], dy = p.pos[1] - ref.pos[1], dz = p.pos[2] - ref.pos[2];
        const float d = dx * dx + dy * dy + dz * dz;
        if (d > far_d) {
            far_d = d;
            far_part = &p;
        }
    }
    if (!far_part || far_d < 0.01f) {
        out[0] = ref.pos[0];
        out[1] = ref.pos[1];
        out[2] = ref.pos[2];
        return true;
    }
    const float len = std::sqrt(far_d);
    const float axis[3] = { (far_part->pos[0] - ref.pos[0]) / len, (far_part->pos[1] - ref.pos[1]) / len, (far_part->pos[2] - ref.pos[2]) / len };
    const float e = reach(*far_part, axis);
    out[0] = far_part->pos[0] + axis[0] * e;
    out[1] = far_part->pos[1] + axis[1] * e;
    out[2] = far_part->pos[2] + axis[2] * e;
    return true;
}

// a gun is a tool with parts, or a model with a handle next to the tool (ACS names it S and the tool name)
bool muzzle(memory::ProcessReader& io, const cache::Snapshot* snap, const float (&cam)[3], float (&out)[3]) {
    std::uint64_t model = 0;
    const std::uint64_t player = snap ? snap->local_player.instance : 0;
    if (ok_addr(player) && io.read(player + Offsets::Player::ModelInstance, model) && ok_addr(model)) {
        std::vector<std::uint64_t> k;
        kids_of(io, model, k);
        Gun gun;
        std::string tool_name;
        for (std::uint64_t c : k) {
            std::string cls;
            if (!class_of(io, c, cls) || cls != "Tool") continue;
            name_of(io, c, tool_name);
            tool_parts(io, c, gun.parts, gun.handle, 2);
            break;
        }
        if (gun.parts.empty()) {
            for (std::uint64_t c : k) {
                std::string cls, nm;
                if (!class_of(io, c, cls) || cls != "Model") continue;
                Gun cand;
                tool_parts(io, c, cand.parts, cand.handle, 2);
                if (cand.handle < 0) continue;
                name_of(io, c, nm);
                if (gun.parts.empty() || (!tool_name.empty() && nm == "S" + tool_name)) gun = cand;
                if (!tool_name.empty() && nm == "S" + tool_name) break;
            }
        }
        if (muzzle_of(gun, out)) {
            g_origin = "gun";
            return true;
        }
        static const char* hands[] = { "RightHand", "Right Arm", "RightLowerArm", "RightUpperArm" };
        for (const char* want : hands) {
            for (std::uint64_t c : k) {
                std::string nm;
                PartInfo p{};
                if (!name_of(io, c, nm) || nm != want || !part_info(io, c, p)) continue;
                out[0] = p.pos[0];
                out[1] = p.pos[1];
                out[2] = p.pos[2];
                g_origin = "hand";
                return true;
            }
        }
    }
    out[0] = cam[0];
    out[1] = cam[1] - 0.7f;
    out[2] = cam[2];
    g_origin = "camera";
    return true;
}
} // namespace

bool enabled() {
    return ui::tracers;
}

void test(memory::ProcessReader& io, std::uintptr_t module, const cache::Snapshot* snap) {
    std::uint64_t fake = 0, dm = 0, ws = 0, cam = 0;
    if (!io.read(module + Offsets::FakeDataModel::Pointer, fake) || !ok_addr(fake)) return;
    if (!io.read(fake + Offsets::FakeDataModel::RealDataModel, dm) || !ok_addr(dm)) return;
    if (!io.read(dm + Offsets::DataModel::Workspace, ws) || !ok_addr(ws)) return;
    if (!io.read(ws + Offsets::Workspace::CurrentCamera, cam) || !ok_addr(cam)) return;
    float rot[9]{};
    float pos[3]{};
    if (!io.read_bytes(cam + Offsets::Camera::Rotation, rot, sizeof(rot)) || !io.read_bytes(cam + Offsets::Camera::Position, pos, sizeof(pos))) return;
    // the look vector is the negated third column of the rotation
    const float look[3] = { -rot[2], -rot[5], -rot[8] };
    const float to[3] = { pos[0] + look[0] * 70.f, pos[1] + look[1] * 70.f, pos[2] + look[2] * 70.f };
    fire(io, snap, to, pos);
}

bool alive() {
    std::lock_guard<std::mutex> lock(g_mx);
    const auto now = Clock::now();
    for (const Shot& s : g_shots)
        if (std::chrono::duration<float>(now - s.at).count() < s.life) return true;
    return false;
}

void fire(memory::ProcessReader& io, const cache::Snapshot* snap, const float (&target)[3], const float (&cam)[3]) {
    if (!ui::tracers) return;
    Shot s{};
    if (!muzzle(io, snap, cam, s.a)) return;
    float d[3] = { target[0] - s.a[0], target[1] - s.a[1], target[2] - s.a[2] };
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 0.5f) return;
    // the hit is on the near side of the part, a point inside it would sit behind its surface
    const float back = len > 3.f ? 0.7f : 0.f;
    for (int i = 0; i < 3; ++i) s.b[i] = target[i] - d[i] / len * back;
    s.life = ui::tracer_life < 0.2f ? 0.2f : ui::tracer_life > 3.f ? 3.f : ui::tracer_life;
    s.at = Clock::now();
    std::lock_guard<std::mutex> lock(g_mx);
    // two shots never leave in the same moment
    if (!g_shots.empty() && s.at - g_shots.back().at < std::chrono::milliseconds(30)) return;
    s.seed = next_seed();
    g_shots.push_back(s);
    if (g_shots.size() > 32) g_shots.erase(g_shots.begin(), g_shots.begin() + 16);
}

bool collect(Frame& out) {
    out = Frame{};
    std::lock_guard<std::mutex> lock(g_mx);
    const auto now = Clock::now();
    for (std::size_t i = 0; i < g_shots.size();) {
        if (std::chrono::duration<float>(now - g_shots[i].at).count() >= g_shots[i].life + 0.05f) g_shots.erase(g_shots.begin() + (std::ptrdiff_t)i);
        else ++i;
    }
    // the newest shots first, the rest does not fit
    for (std::size_t i = g_shots.size(); i-- > 0 && out.count < k_max_shots;) {
        const Shot& s = g_shots[i];
        float* a = out.shots[out.count * 3];
        float* b = out.shots[out.count * 3 + 1];
        float* r = out.shots[out.count * 3 + 2];
        std::memcpy(a, s.a, sizeof(s.a));
        std::memcpy(b, s.b, sizeof(s.b));
        a[3] = std::chrono::duration<float>(now - s.at).count();
        b[3] = s.life;
        r[0] = s.seed;
        ++out.count;
    }
    if (!out.count) return false;
    const float beams = (float)(ui::tracer_beams < 1 ? 1 : ui::tracer_beams > 6 ? 6 : ui::tracer_beams);
    out.head[0][0] = (float)out.count;
    out.head[0][1] = beams;
    out.head[0][2] = ui::tracer_width;
    out.head[0][3] = ui::tracer_glow * ui::tracer_glow_col[3];
    out.head[1][0] = ui::tracer_core_col[0];
    out.head[1][1] = ui::tracer_core_col[1];
    out.head[1][2] = ui::tracer_core_col[2];
    out.head[1][3] = ui::tracer_flare;
    out.head[2][0] = ui::tracer_glow_col[0];
    out.head[2][1] = ui::tracer_glow_col[1];
    out.head[2][2] = ui::tracer_glow_col[2];
    out.head[2][3] = ui::tracer_curve;
    out.head[3][0] = ui::tracer_speed;
    out.head[3][1] = ui::tracer_walls ? 1.f : 0.f;
    // the shader adds the time its frame clock has run since this stamp to the ages above
    LARGE_INTEGER freq{}, ticks{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&ticks);
    const std::uint32_t stamp = (std::uint32_t)ticks.QuadPart;
    out.head[3][2] = freq.QuadPart > 0 ? (float)(1.0 / (double)freq.QuadPart) : 0.f;
    std::memcpy(&out.head[3][3], &stamp, sizeof(stamp));
    out.head[4][0] = ui::tracer_run;
    return true;
}

const char* origin() {
    return g_origin;
}

} // namespace cheat::tracer
