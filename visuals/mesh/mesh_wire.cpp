#include "mesh_wire.h"

#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../ui/imgui_ui.h"
#include "../../../gui/imgui/imgui.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "crypt32.lib")

namespace cheat::mesh_wire {
namespace {
constexpr int k_ball = 0;
constexpr int k_block = 1;
constexpr int k_cylinder = 2;
constexpr int k_wedge = 3;
constexpr int k_corner = 4;
constexpr int k_fit = 1;
constexpr int k_special = 2;

struct Solid {
    std::uintptr_t inst = 0;
    std::uintptr_t prim = 0;
    int shape = k_block;
    int kind = 0;
    std::uint64_t asset = 0;
    float scale[3]{ 1.f, 1.f, 1.f };
    float offset[3]{};
};

struct Frame {
    float r[3][3]{};
    float x = 0.f, y = 0.f, z = 0.f;
};

struct Tri {
    std::vector<float> xyz;
    std::vector<std::uint32_t> edges;
    float lo[3]{ 1.0e30f, 1.0e30f, 1.0e30f };
    float hi[3]{ -1.0e30f, -1.0e30f, -1.0e30f };
};

bool ok_ptr(std::uintptr_t p) { return p > 0x10000 && p < 0x7fffffffffffull; }

bool read_sso(memory::ProcessReader& io, std::uintptr_t field, std::string& out, std::uint64_t cap_lim) {
    out.clear();
    std::uint64_t len = 0;
    std::uint64_t cap = 0;
    if (!io.read(field + 0x10, len) || !io.read(field + 0x18, cap) || len == 0 || len > cap_lim) return false;
    std::uintptr_t text = field;
    if (cap >= 16) {
        if (!io.read(field, text) || !ok_ptr(text)) return false;
    }
    out.resize(static_cast<std::size_t>(len));
    if (!io.read_bytes(text, out.data(), out.size())) {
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
    return read_sso(io, name, out, 64);
}

void children(memory::ProcessReader& io, std::uintptr_t parent, std::vector<std::uintptr_t>& out) {
    out.clear();
    std::uintptr_t kids = 0;
    if (!io.read(parent + Offsets::Instance::ChildrenStart, kids) || !ok_ptr(kids)) return;
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    if (!io.read(kids, begin) || !io.read(kids + Offsets::Instance::ChildrenEnd, end)) return;
    if (!ok_ptr(begin) || end <= begin || end - begin > 0x20000) return;
    const std::size_t n = (end - begin) / Offsets::Instance::ChildrenStride;
    const std::size_t cap = n > 512 ? 512 : n;
    for (std::size_t i = 0; i < cap; ++i) {
        std::uintptr_t inst = 0;
        if (!io.read(begin + i * Offsets::Instance::ChildrenStride, inst) || !ok_ptr(inst)) continue;
        out.push_back(inst);
    }
}

bool solid_class(const std::string& cls) {
    return cls == "Part" || cls == "MeshPart" || cls == "UnionOperation" || cls == "WedgePart" || cls == "CornerWedgePart" ||
        cls == "SpawnLocation" || cls == "Seat" || cls == "VehicleSeat" || cls == "TrussPart";
}

int shape_of(const std::string& cls, std::uint32_t raw) {
    if (cls == "WedgePart") return k_wedge;
    if (cls == "CornerWedgePart") return k_corner;
    if (raw > 4) return k_block;
    return static_cast<int>(raw);
}

std::uint64_t parse_asset(const std::string& s) {
    const char* id = std::strstr(s.c_str(), "id=");
    if (id) return std::strtoull(id + 3, nullptr, 10);
    const char* sl = std::strstr(s.c_str(), "://");
    if (sl && sl[3] >= '0' && sl[3] <= '9') return std::strtoull(sl + 3, nullptr, 10);
    if (!s.empty() && s[0] >= '0' && s[0] <= '9') return std::strtoull(s.c_str(), nullptr, 10);
    return 0;
}

std::uint64_t asset_at(memory::ProcessReader& io, std::uintptr_t field) {
    std::string text;
    if (!read_sso(io, field, text, 240)) return 0;
    return parse_asset(text);
}

std::uintptr_t workspace_of(memory::ProcessReader& io, std::uintptr_t module) {
    std::uintptr_t fake = 0;
    std::uintptr_t dm = 0;
    if (!io.read(module + Offsets::FakeDataModel::Pointer, fake) || !ok_ptr(fake)) return 0;
    if (!io.read(fake + Offsets::FakeDataModel::RealDataModel, dm) || !ok_ptr(dm)) return 0;
    std::uintptr_t ws = 0;
    if (!io.read(dm + Offsets::DataModel::Workspace, ws) || !ok_ptr(ws)) return 0;
    return ws;
}

struct Spec {
    std::uint64_t asset = 0;
    float scale[3]{ 1.f, 1.f, 1.f };
    float offset[3]{};
};

void gather(memory::ProcessReader& io, std::uintptr_t inst, int depth, std::vector<Solid>& solids, std::unordered_set<std::uintptr_t>& cyl, std::unordered_map<std::uintptr_t, Spec>& specs) {
    if (depth > 14 || solids.size() > 1200) return;
    std::vector<std::uintptr_t> kids;
    children(io, inst, kids);
    for (std::uintptr_t kid : kids) {
        std::string cls;
        if (!class_name(io, kid, cls)) {
            gather(io, kid, depth + 1, solids, cyl, specs);
            continue;
        }
        if (cls == "CylinderMesh") {
            std::uintptr_t parent = 0;
            if (io.read(kid + Offsets::Instance::Parent, parent) && ok_ptr(parent)) cyl.insert(parent);
        } else if (cls == "SpecialMesh") {
            std::uintptr_t parent = 0;
            if (io.read(kid + Offsets::Instance::Parent, parent) && ok_ptr(parent)) {
                Spec sp;
                sp.asset = asset_at(io, kid + Offsets::SpecialMesh::MeshId);
                io.read_bytes(kid + Offsets::SpecialMesh::Scale, sp.scale, sizeof(sp.scale));
                io.read_bytes(kid + Offsets::SpecialMesh::Offset, sp.offset, sizeof(sp.offset));
                if (sp.asset) specs[parent] = sp;
            }
        } else if (solid_class(cls)) {
            std::uintptr_t prim = 0;
            float trans = 0.f;
            io.read(kid + Offsets::BasePart::Transparency, trans);
            if (trans < 0.98f && io.read(kid + Offsets::BasePart::Primitive, prim) && ok_ptr(prim)) {
                std::uint32_t raw = k_block;
                io.read(kid + Offsets::BasePart::Shape, raw);
                Solid s;
                s.inst = kid;
                s.prim = prim;
                s.shape = shape_of(cls, raw);
                if (cls == "MeshPart") {
                    s.asset = asset_at(io, kid + Offsets::MeshPart::MeshId);
                    if (s.asset) s.kind = k_fit;
                }
                solids.push_back(s);
            }
        }
        gather(io, kid, depth + 1, solids, cyl, specs);
    }
}

bool w2s(const float v[4][4], float sw, float sh, float x, float y, float z, float& sx, float& sy) {
    const float cx = v[0][0] * x + v[0][1] * y + v[0][2] * z + v[0][3];
    const float cy = v[1][0] * x + v[1][1] * y + v[1][2] * z + v[1][3];
    const float cw = v[3][0] * x + v[3][1] * y + v[3][2] * z + v[3][3];
    if (cw < 0.1f) return false;
    sx = sw * 0.5f * (cx / cw) + sw * 0.5f;
    sy = -sh * 0.5f * (cy / cw) + sh * 0.5f;
    return true;
}

void to_world(const Frame& f, float lx, float ly, float lz, float& x, float& y, float& z) {
    x = f.x + f.r[0][0] * lx + f.r[0][1] * ly + f.r[0][2] * lz;
    y = f.y + f.r[1][0] * lx + f.r[1][1] * ly + f.r[1][2] * lz;
    z = f.z + f.r[2][0] * lx + f.r[2][1] * ly + f.r[2][2] * lz;
}

struct P {
    float x, y, z;
};

void edge(ImDrawList* draw, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, P a, P b) {
    float ax, ay, az, bx, by, bz;
    to_world(f, a.x, a.y, a.z, ax, ay, az);
    to_world(f, b.x, b.y, b.z, bx, by, bz);
    float sx0, sy0, sx1, sy1;
    if (!w2s(view, sw, sh, ax, ay, az, sx0, sy0) || !w2s(view, sw, sh, bx, by, bz, sx1, sy1)) return;
    draw->AddLine(ImVec2(sx0, sy0), ImVec2(sx1, sy1), col, 1.f);
}

void ring(ImDrawList* draw, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, int axis, float hx, float hy, float hz, float along) {
    constexpr int k_n = 20;
    P prev{};
    bool have = false;
    for (int i = 0; i <= k_n; ++i) {
        const float t = 6.2831853f * static_cast<float>(i) / k_n;
        const float c = std::cos(t);
        const float s = std::sin(t);
        P p{};
        if (axis == 0) p = { along, c * hy, s * hz };
        else if (axis == 1) p = { c * hx, along, s * hz };
        else p = { c * hx, s * hy, along };
        if (have) edge(draw, view, sw, sh, col, f, prev, p);
        prev = p;
        have = true;
    }
}

void draw_block(ImDrawList* draw, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, float hx, float hy, float hz) {
    const P c[8] = {
        { -hx, -hy, -hz }, { hx, -hy, -hz }, { -hx, hy, -hz }, { hx, hy, -hz },
        { -hx, -hy, hz }, { hx, -hy, hz }, { -hx, hy, hz }, { hx, hy, hz },
    };
    const int e[] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7 };
    for (int i = 0; i < 24; i += 2) edge(draw, view, sw, sh, col, f, c[e[i]], c[e[i + 1]]);
}

void draw_wedge(ImDrawList* draw, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, float hx, float hy, float hz) {
    const P a{ -hx, -hy, -hz }, b{ hx, -hy, -hz }, c{ hx, -hy, hz }, d{ -hx, -hy, hz }, e{ -hx, hy, -hz }, g{ hx, hy, -hz };
    const P seg[][2] = { { a, b }, { b, c }, { c, d }, { d, a }, { e, g }, { a, e }, { b, g }, { e, d }, { g, c } };
    for (const auto& s : seg) edge(draw, view, sw, sh, col, f, s[0], s[1]);
}

void draw_corner(ImDrawList* draw, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, float hx, float hy, float hz) {
    const P a{ -hx, -hy, -hz }, b{ hx, -hy, -hz }, c{ -hx, -hy, hz }, d{ -hx, hy, -hz };
    const P seg[][2] = { { a, b }, { a, c }, { b, c }, { a, d }, { b, d }, { c, d } };
    for (const auto& s : seg) edge(draw, view, sw, sh, col, f, s[0], s[1]);
}

void draw_primitive(ImDrawList* draw, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, float hx, float hy, float hz, int shape) {
    if (shape == k_ball) {
        ring(draw, view, sw, sh, col, f, 0, hx, hy, hz, 0.f);
        ring(draw, view, sw, sh, col, f, 1, hx, hy, hz, 0.f);
        ring(draw, view, sw, sh, col, f, 2, hx, hy, hz, 0.f);
        return;
    }
    if (shape == k_cylinder) {
        ring(draw, view, sw, sh, col, f, 1, hx, hy, hz, hy);
        ring(draw, view, sw, sh, col, f, 1, hx, hy, hz, -hy);
        edge(draw, view, sw, sh, col, f, { hx, -hy, 0.f }, { hx, hy, 0.f });
        edge(draw, view, sw, sh, col, f, { -hx, -hy, 0.f }, { -hx, hy, 0.f });
        edge(draw, view, sw, sh, col, f, { 0.f, -hy, hz }, { 0.f, hy, hz });
        edge(draw, view, sw, sh, col, f, { 0.f, -hy, -hz }, { 0.f, hy, -hz });
        return;
    }
    if (shape == k_wedge) {
        draw_wedge(draw, view, sw, sh, col, f, hx, hy, hz);
        return;
    }
    if (shape == k_corner) {
        draw_corner(draw, view, sw, sh, col, f, hx, hy, hz);
        return;
    }
    draw_block(draw, view, sw, sh, col, f, hx, hy, hz);
}

std::uint16_t rd16(const std::uint8_t* p) { std::uint16_t v; std::memcpy(&v, p, 2); return v; }
std::uint32_t rd32(const std::uint8_t* p) { std::uint32_t v; std::memcpy(&v, p, 4); return v; }

void grow(Tri& o, float x, float y, float z) {
    if (x < o.lo[0]) o.lo[0] = x;
    if (y < o.lo[1]) o.lo[1] = y;
    if (z < o.lo[2]) o.lo[2] = z;
    if (x > o.hi[0]) o.hi[0] = x;
    if (y > o.hi[1]) o.hi[1] = y;
    if (z > o.hi[2]) o.hi[2] = z;
}

bool finite3(float x, float y, float z) {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::fabs(x) < 1.0e6f && std::fabs(y) < 1.0e6f && std::fabs(z) < 1.0e6f;
}

void push_edges(Tri& o, const std::uint8_t* faces, std::uint32_t face_n, std::uint32_t stride, std::uint32_t vc) {
    const std::uint32_t step = face_n > 1200 ? (face_n + 1199) / 1200 : 1;
    std::unordered_set<std::uint64_t> seen;
    seen.reserve(static_cast<std::size_t>(face_n / step) * 3);
    auto add = [&](std::uint32_t a, std::uint32_t b) {
        if (a >= vc || b >= vc || a == b) return;
        if (a > b) std::swap(a, b);
        const std::uint64_t key = (static_cast<std::uint64_t>(a) << 32) | b;
        if (!seen.insert(key).second) return;
        if (o.edges.size() >= 8000) return;
        o.edges.push_back(a);
        o.edges.push_back(b);
    };
    for (std::uint32_t f = 0; f < face_n; f += step) {
        const std::uint8_t* p = faces + static_cast<std::size_t>(f) * stride;
        std::uint32_t i0, i1, i2;
        if (stride == 6) {
            i0 = rd16(p);
            i1 = rd16(p + 2);
            i2 = rd16(p + 4);
        } else {
            i0 = rd32(p);
            i1 = rd32(p + 4);
            i2 = rd32(p + 8);
        }
        add(i0, i1);
        add(i1, i2);
        add(i2, i0);
    }
}

bool load_positions(Tri& o, const std::uint8_t* verts, std::uint32_t vc, std::uint32_t vs, float mul) {
    if (vs < 12 || vc == 0 || vc > 150000) return false;
    o.xyz.resize(static_cast<std::size_t>(vc) * 3);
    for (std::uint32_t i = 0; i < vc; ++i) {
        float x, y, z;
        std::memcpy(&x, verts + static_cast<std::size_t>(i) * vs, 4);
        std::memcpy(&y, verts + static_cast<std::size_t>(i) * vs + 4, 4);
        std::memcpy(&z, verts + static_cast<std::size_t>(i) * vs + 8, 4);
        x *= mul;
        y *= mul;
        z *= mul;
        if (!finite3(x, y, z)) x = y = z = 0.f;
        o.xyz[i * 3] = x;
        o.xyz[i * 3 + 1] = y;
        o.xyz[i * 3 + 2] = z;
        grow(o, x, y, z);
    }
    return true;
}

bool parse_v1(const std::uint8_t* d, std::size_t n, Tri& o) {
    std::vector<float> g;
    g.reserve(256);
    for (std::size_t i = 0; i < n; ++i) {
        if (d[i] != '[') continue;
        char tmp[160];
        std::size_t k = 0;
        ++i;
        while (i < n && d[i] != ']' && k + 1 < sizeof(tmp)) tmp[k++] = static_cast<char>(d[i++]);
        tmp[k] = 0;
        float a = 0, b = 0, c = 0;
        if (sscanf_s(tmp, "%f,%f,%f", &a, &b, &c) == 3) {
            g.push_back(a);
            g.push_back(b);
            g.push_back(c);
        }
    }
    const std::size_t groups = g.size() / 3;
    if (groups < 9) return false;
    const std::uint32_t vc = static_cast<std::uint32_t>(groups / 3);
    if (vc > 150000) return false;
    o.xyz.resize(static_cast<std::size_t>(vc) * 3);
    for (std::uint32_t i = 0; i < vc; ++i) {
        const float x = g[(static_cast<std::size_t>(i) * 9)] * 0.5f;
        const float y = g[(static_cast<std::size_t>(i) * 9) + 1] * 0.5f;
        const float z = g[(static_cast<std::size_t>(i) * 9) + 2] * 0.5f;
        o.xyz[i * 3] = x;
        o.xyz[i * 3 + 1] = y;
        o.xyz[i * 3 + 2] = z;
        grow(o, x, y, z);
    }
    std::vector<std::uint8_t> idx(static_cast<std::size_t>(vc) * 12);
    for (std::uint32_t i = 0; i < vc; i += 3) {
        std::memcpy(idx.data() + static_cast<std::size_t>(i) * 4, &i, 4);
        const std::uint32_t i1 = i + 1;
        const std::uint32_t i2 = i + 2;
        std::memcpy(idx.data() + (static_cast<std::size_t>(i) + 1) * 4, &i1, 4);
        std::memcpy(idx.data() + (static_cast<std::size_t>(i) + 2) * 4, &i2, 4);
    }
    push_edges(o, idx.data(), vc / 3, 12, vc);
    return !o.edges.empty();
}

bool parse_v23(const std::uint8_t* d, std::size_t n, int major, Tri& o) {
    if (n < 16) return false;
    const std::uint16_t hs = rd16(d);
    const std::uint32_t vs = d[2];
    const std::uint32_t fs = d[3];
    std::uint32_t vc = 0;
    std::uint32_t fc = 0;
    std::uint32_t lods = 0;
    std::size_t face_at = 0;
    if (major == 2) {
        if (hs < 12 || hs > 64) return false;
        vc = rd32(d + 4);
        fc = rd32(d + 8);
        face_at = static_cast<std::size_t>(hs) + static_cast<std::size_t>(vc) * vs;
    } else {
        if (hs < 16 || hs > 64) return false;
        lods = rd16(d + 6);
        vc = rd32(d + 8);
        fc = rd32(d + 12);
        face_at = static_cast<std::size_t>(hs) + static_cast<std::size_t>(vc) * vs;
    }
    if (fc == 0 || face_at > n) return false;
    const std::uint32_t stride = fs == 6 ? 6u : 12u;
    if (face_at + static_cast<std::size_t>(fc) * stride > n) return false;
    std::uint32_t keep = fc;
    if (major == 3 && lods >= 2 && lods < 32) {
        const std::size_t lod_at = face_at + static_cast<std::size_t>(fc) * stride;
        if (lod_at + 8 <= n) {
            const std::uint32_t l1 = rd32(d + lod_at + 4);
            if (l1 > 0 && l1 <= fc) keep = l1;
        }
    }
    if (!load_positions(o, d + hs, vc, vs, 1.f)) return false;
    push_edges(o, d + face_at, keep, stride, vc);
    return !o.edges.empty();
}

bool parse_v45(const std::uint8_t* d, std::size_t n, int major, Tri& o) {
    const std::size_t hs = major == 5 ? 32 : 24;
    if (n < hs) return false;
    if (rd16(d) != hs) return false;
    const std::uint32_t vc = rd32(d + 4);
    const std::uint32_t fc = rd32(d + 8);
    const std::uint32_t lods = rd16(d + 12);
    const std::uint32_t bones = rd16(d + 14);
    if (vc == 0 || fc == 0 || vc > 150000 || fc > 300000) return false;
    std::size_t at = hs;
    if (at + static_cast<std::size_t>(vc) * 40 > n) return false;
    const std::uint8_t* verts = d + at;
    at += static_cast<std::size_t>(vc) * 40;
    if (bones) {
        if (at + static_cast<std::size_t>(vc) * 8 > n) return false;
        at += static_cast<std::size_t>(vc) * 8;
    }
    if (at + static_cast<std::size_t>(fc) * 12 > n) return false;
    std::uint32_t keep = fc;
    if (lods >= 2 && lods < 32 && at + static_cast<std::size_t>(fc) * 12 + 8 <= n) {
        const std::uint32_t l1 = rd32(d + at + static_cast<std::size_t>(fc) * 12 + 4);
        if (l1 > 0 && l1 <= fc) keep = l1;
    }
    if (!load_positions(o, verts, vc, 40, 1.f)) return false;
    push_edges(o, d + at, keep, 12, vc);
    return !o.edges.empty();
}

bool parse_mesh(const std::uint8_t* d, std::size_t n, Tri& o) {
    if (n >= 3 && d[0] == 0xef && d[1] == 0xbb && d[2] == 0xbf) {
        d += 3;
        n -= 3;
    }
    if (n < 14 || std::memcmp(d, "version ", 8) != 0 || d[8] < '1' || d[8] > '5') return false;
    std::size_t body = 0;
    while (body < n && d[body] != '\n') ++body;
    if (body >= n) return false;
    ++body;
    const int major = d[8] - '0';
    if (major == 1) return parse_v1(d + body, n - body, o);
    if (major == 2 || major == 3) return parse_v23(d + body, n - body, major, o);
    return parse_v45(d + body, n - body, major, o);
}

int b64_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool b64_dec(const std::string& in, std::vector<std::uint8_t>& out) {
    out.clear();
    int val = 0;
    int bits = -8;
    for (char c : in) {
        if (c == '=' || c == '"' || c == '\r' || c == '\n') break;
        const int v = b64_val(c);
        if (v < 0) continue;
        val = (val << 6) + v;
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<std::uint8_t>((val >> bits) & 0xff));
            bits -= 8;
        }
    }
    return !out.empty();
}

std::string session_cookie() {
    wchar_t path[MAX_PATH]{};
    if (!ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Roblox\\LocalStorage\\RobloxCookies.dat", path, MAX_PATH)) return {};
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    char buf[65536];
    DWORD got = 0;
    const BOOL read = ReadFile(file, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(file);
    if (!read || got < 32) return {};
    buf[got] = 0;
    const char* key = std::strstr(buf, "\"CookiesData\":\"");
    if (!key) return {};
    key += 15;
    const char* end = std::strchr(key, '"');
    if (!end || end - key < 8) return {};
    std::vector<std::uint8_t> blob;
    if (!b64_dec(std::string(key, end), blob)) return {};
    DATA_BLOB inn{};
    DATA_BLOB out{};
    inn.pbData = blob.data();
    inn.cbData = static_cast<DWORD>(blob.size());
    if (!CryptUnprotectData(&inn, nullptr, nullptr, nullptr, nullptr, 0, &out) || !out.pbData || !out.cbData) return {};
    std::string plain(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    const std::string mark = "\t.ROBLOSECURITY\t";
    const std::size_t at = plain.find(mark);
    if (at == std::string::npos) return {};
    const std::size_t from = at + mark.size();
    const std::size_t to = plain.find_first_of(";\r\n", from);
    if (to == std::string::npos || to <= from) return {};
    return plain.substr(from, to - from);
}

struct Http {
    HINTERNET h = nullptr;
    ~Http() { if (h) WinHttpCloseHandle(h); }
};

bool http_get(std::uint64_t id, const std::string& cookie, std::vector<std::uint8_t>& body, int& status) {
    body.clear();
    status = 0;
    Http ses{ WinHttpOpen(L"Roblox/WinHttp", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) };
    if (!ses.h) return false;
    WinHttpSetTimeouts(ses.h, 4000, 4000, 8000, 8000);
    Http con{ WinHttpConnect(ses.h, L"assetdelivery.roblox.com", INTERNET_DEFAULT_HTTPS_PORT, 0) };
    if (!con.h) return false;
    wchar_t path[96];
    swprintf_s(path, L"/v1/asset/?id=%llu", static_cast<unsigned long long>(id));
    Http req{ WinHttpOpenRequest(con.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) };
    if (!req.h) return false;
    DWORD dec = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    WinHttpSetOption(req.h, WINHTTP_OPTION_DECOMPRESSION, &dec, sizeof(dec));
    std::wstring hdr;
    const wchar_t* extra = WINHTTP_NO_ADDITIONAL_HEADERS;
    if (!cookie.empty()) {
        hdr = L"Cookie: .ROBLOSECURITY=";
        hdr.append(cookie.begin(), cookie.end());
        hdr += L"\r\n";
        extra = hdr.c_str();
    }
    if (!WinHttpSendRequest(req.h, extra, extra == WINHTTP_NO_ADDITIONAL_HEADERS ? 0 : (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) return false;
    if (!WinHttpReceiveResponse(req.h, nullptr)) return false;
    DWORD code = 0;
    DWORD sz = sizeof(code);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    status = static_cast<int>(code);
    if (code != 200) return false;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) return false;
        if (!avail) break;
        if (body.size() + avail > 8 * 1024 * 1024) return false;
        const std::size_t at = body.size();
        body.resize(at + avail);
        DWORD got = 0;
        if (!WinHttpReadData(req.h, body.data() + at, avail, &got)) return false;
        body.resize(at + got);
        if (!got) break;
    }
    return !body.empty();
}

std::mutex g_mu;
std::condition_variable g_cv;
std::deque<std::uint64_t> g_q;
std::unordered_set<std::uint64_t> g_inflight;
std::unordered_set<std::uint64_t> g_dead;
std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> g_retry;
std::unordered_map<std::uint64_t, std::shared_ptr<Tri>> g_ready;
std::string g_cookie;

void worker() {
    for (;;) {
        std::uint64_t id = 0;
        {
            std::unique_lock lock(g_mu);
            g_cv.wait(lock, [] { return !g_q.empty(); });
            id = g_q.front();
            g_q.pop_front();
            if (g_cookie.empty()) g_cookie = session_cookie();
        }
        std::vector<std::uint8_t> bytes;
        int status = 0;
        std::string cookie;
        {
            std::lock_guard lock(g_mu);
            cookie = g_cookie;
        }
        const bool got = http_get(id, cookie, bytes, status);
        std::shared_ptr<Tri> tri;
        bool fatal = status == 401 || status == 403 || status == 404;
        if (got) {
            tri = std::make_shared<Tri>();
            if (!parse_mesh(bytes.data(), bytes.size(), *tri)) {
                tri.reset();
                fatal = true;
            }
        }
        std::lock_guard lock(g_mu);
        g_inflight.erase(id);
        if (tri) g_ready[id] = std::move(tri);
        else if (fatal) g_dead.insert(id);
        else g_retry[id] = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    }
}

void boot() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread(worker).detach();
        std::thread(worker).detach();
    });
}

void want(std::uint64_t id) {
    if (!id) return;
    boot();
    std::lock_guard lock(g_mu);
    if (g_ready.count(id) || g_inflight.count(id) || g_dead.count(id)) return;
    const auto it = g_retry.find(id);
    if (it != g_retry.end() && it->second > std::chrono::steady_clock::now()) return;
    g_retry.erase(id);
    g_inflight.insert(id);
    g_q.push_back(id);
    g_cv.notify_one();
}

std::shared_ptr<Tri> cached(std::uint64_t id) {
    std::lock_guard lock(g_mu);
    const auto it = g_ready.find(id);
    return it == g_ready.end() ? nullptr : it->second;
}

P local_of(const Tri& mesh, const Solid& s, const float size[3], std::uint32_t index) {
    const float x = mesh.xyz[index * 3];
    const float y = mesh.xyz[index * 3 + 1];
    const float z = mesh.xyz[index * 3 + 2];
    if (s.kind == k_special) return { x * s.scale[0] + s.offset[0], y * s.scale[1] + s.offset[1], z * s.scale[2] + s.offset[2] };
    float ext[3] = { mesh.hi[0] - mesh.lo[0], mesh.hi[1] - mesh.lo[1], mesh.hi[2] - mesh.lo[2] };
    float mid[3] = { (mesh.hi[0] + mesh.lo[0]) * 0.5f, (mesh.hi[1] + mesh.lo[1]) * 0.5f, (mesh.hi[2] + mesh.lo[2]) * 0.5f };
    for (int a = 0; a < 3; ++a)
        if (ext[a] < 1.0e-5f) ext[a] = 1.f;
    const float src[3] = { x, y, z };
    return { (src[0] - mid[0]) / ext[0] * size[0], (src[1] - mid[1]) / ext[1] * size[1], (src[2] - mid[2]) / ext[2] * size[2] };
}

void draw_tri(ImDrawList* dl, const float view[4][4], float sw, float sh, ImU32 col, const Frame& f, const Solid& s, const float size[3], const Tri& mesh) {
    const std::uint32_t vc = static_cast<std::uint32_t>(mesh.xyz.size() / 3);
    for (std::size_t e = 0; e + 1 < mesh.edges.size(); e += 2) {
        const std::uint32_t a = mesh.edges[e];
        const std::uint32_t b = mesh.edges[e + 1];
        if (a >= vc || b >= vc) continue;
        edge(dl, view, sw, sh, col, f, local_of(mesh, s, size, a), local_of(mesh, s, size, b));
    }
}
} // namespace

void draw(memory::ProcessReader& io, std::uintptr_t module, float sw, float sh) {
    if (!ui::mesh_wire || !module || sw < 2.f || sh < 2.f) return;
    std::uintptr_t ve = 0;
    if (!io.read(module + Offsets::VisualEngine::Pointer, ve) || !ok_ptr(ve)) return;
    float view[4][4]{};
    if (!io.read(ve + Offsets::VisualEngine::ViewMatrix, view)) return;

    static std::vector<Solid> solids;
    static std::uintptr_t cached_ws = 0;
    static std::chrono::steady_clock::time_point next{};
    const auto now = std::chrono::steady_clock::now();
    const std::uintptr_t ws = workspace_of(io, module);
    if (!ws) return;
    if (ws != cached_ws || now >= next) {
        solids.clear();
        std::unordered_set<std::uintptr_t> cyl;
        std::unordered_map<std::uintptr_t, Spec> specs;
        std::vector<Solid> found;
        gather(io, ws, 0, found, cyl, specs);
        for (Solid& s : found) {
            if (cyl.count(s.inst)) s.shape = k_cylinder;
            const auto it = specs.find(s.inst);
            if (it != specs.end() && s.kind != k_fit) {
                s.asset = it->second.asset;
                s.kind = k_special;
                std::memcpy(s.scale, it->second.scale, sizeof(s.scale));
                std::memcpy(s.offset, it->second.offset, sizeof(s.offset));
            }
        }
        solids.swap(found);
        cached_ws = ws;
        next = now + std::chrono::milliseconds(400);
    }

    const float* c = ui::mesh_colour;
    const ImU32 col = IM_COL32((int)(c[0] * 255.f), (int)(c[1] * 255.f), (int)(c[2] * 255.f), (int)(c[3] * 255.f));
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (const Solid& s : solids) {
        Frame f{};
        float size[3]{};
        if (!io.read_bytes(s.prim + Offsets::Primitive::Rotation, &f, sizeof(f))) continue;
        if (!io.read_bytes(s.prim + Offsets::Primitive::Size, size, sizeof(size))) continue;
        if (size[0] < 0.05f || size[1] < 0.05f || size[2] < 0.05f || size[0] > 4000.f || size[1] > 4000.f || size[2] > 4000.f) continue;
        if (s.kind && s.asset) {
            want(s.asset);
            if (const std::shared_ptr<Tri> mesh = cached(s.asset)) {
                draw_tri(dl, view, sw, sh, col, f, s, size, *mesh);
                continue;
            }
        }
        draw_primitive(dl, view, sw, sh, col, f, size[0] * 0.5f, size[1] * 0.5f, size[2] * 0.5f, s.shape);
    }
}
} // namespace cheat::mesh_wire
