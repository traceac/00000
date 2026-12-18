#include "raycast.h"
#include "instance.h"
#include "object.h"
#include "vector.h"
#include "../core/link.h"
#include "enum-desc/enum_desc.h"
#include "../gate/call_gate.h"
#include "../reflect/reflect.h"
#include "../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::luavm::game::ray {
namespace {
constexpr int k_max = 48;
constexpr float k_step = 0.01f;

struct Params {
    bool water = false;
    bool brute = false;
    bool collide = false;
    bool include = false;
    std::string group;
    std::vector<std::uint64_t> list;
};

bool flag(lua_State* L, int idx, const char* key) {
    lua_getfield(L, idx, key);
    const bool on = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return on;
}

void read_params(lua_State* L, int idx, Params& p) {
    if (lua_isnoneornil(L, idx)) return;
    luaL_checktype(L, idx, LUA_TTABLE);
    p.water = flag(L, idx, "IgnoreWater");
    p.brute = flag(L, idx, "BruteForceAllSlow");
    p.collide = flag(L, idx, "RespectCanCollide");
    lua_getfield(L, idx, "CollisionGroup");
    if (lua_type(L, -1) == LUA_TSTRING) p.group = lua_tostring(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, idx, "FilterType");
    if (const char* name = enum_desc::name_of(L, -1)) p.include = std::strcmp(name, "Include") == 0;
    else if (lua_type(L, -1) == LUA_TSTRING) p.include = std::strcmp(lua_tostring(L, -1), "Include") == 0;
    else if (lua_isnumber(L, -1)) p.include = lua_tointeger(L, -1) == 1;
    lua_pop(L, 1);
    lua_getfield(L, idx, "FilterDescendantsInstances");
    if (lua_istable(L, -1)) {
        const lua_Integer n = (lua_Integer)luaL_len(L, -1);
        for (lua_Integer i = 1; i <= n; ++i) {
            lua_rawgeti(L, -1, i);
            std::uint64_t inst = 0;
            if (read_instance(L, -1, inst)) p.list.push_back(inst);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}

bool listed(std::uint64_t inst, const std::vector<std::uint64_t>& list) {
    for (int i = 0; inst && i < 64; ++i) {
        for (std::uint64_t x : list)
            if (x == inst) return true;
        inst = parent_of(inst);
    }
    return false;
}

float length(const float (&v)[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

bool in_image(std::uintptr_t p) { return p >= module() && p < module() + module_size(); }

// silent aim leaves its thunk in the slot, the original address is the imm64 of the last mov rax, imm64 before call rax
bool original_of(std::uintptr_t& fn) {
    if (in_image(fn)) return true;
    std::uint8_t code[0x200]{};
    if (!io().read_bytes(fn, code, sizeof(code))) return false;
    for (std::size_t i = 0; i + 12 <= sizeof(code); ++i) {
        if (code[i] != 0x48 || code[i + 1] != 0xB8 || code[i + 10] != 0xFF || code[i + 11] != 0xD0) continue;
        std::uintptr_t orig = 0;
        std::memcpy(&orig, code + i + 2, 8);
        if (!in_image(orig)) continue;
        fn = orig;
        return true;
    }
    return false;
}

int l_raycast(lua_State* L) {
    std::uint64_t ws = 0;
    if (!read_instance(L, 1, ws)) return luaL_error(L, "use workspace:Raycast(origin, direction, params)");
    float org[3];
    float dir[3];
    if (!read_vector(L, 2, org) || !read_vector(L, 3, dir)) return luaL_error(L, "Raycast expects (Vector3, Vector3 [, params])");
    Params p;
    read_params(L, 4, p);
    if (length(dir) <= 0.f) return luaL_error(L, "Raycast: direction is zero");
    reflect::Member m;
    std::uintptr_t fn = 0;
    std::int32_t adjust[2]{};
    std::uintptr_t vbptr = 0;
    std::int32_t vbase = 0;
    if (!reflect::member(ws, "Raycast", m) || !io().read(m.desc + Offsets::Reflection::BoundFn, fn) || !original_of(fn) ||
        !io().read_bytes(m.desc + Offsets::Reflection::FuncAdjust, adjust, sizeof(adjust)) ||
        !io().read(ws + Offsets::WorldRoot::VbPtr, vbptr) || !plausible(vbptr) || !io().read(vbptr + adjust[1], vbase))
        return luaL_error(L, "Raycast is not available");
    const std::uintptr_t self = (std::uintptr_t)((std::int64_t)ws + vbase + adjust[0] + (std::int64_t)Offsets::WorldRoot::VbPtr);
    if (!gate::ready()) return luaL_error(L, "Raycast: gate %s", gate::status());
    std::uint64_t hit_inst = 0;
    float pos[3]{};
    float normal[3]{};
    std::int32_t material = 0;
    float total = 0.f;
    bool hit = false;
    bool failed = false;
    {
        std::lock_guard<std::mutex> lock(gate::scratch_lock());
        const std::uintptr_t r = gate::scratch() + 0x700;
        for (int step = 0; step < k_max && !hit && !failed; ++step) {
            std::uint8_t params[Offsets::LuaRaycastParams::Size]{};
            params[Offsets::LuaRaycastParams::IgnoreWater] = p.water;
            params[Offsets::LuaRaycastParams::BruteForceAllSlow] = p.brute;
            params[Offsets::LuaRaycastParams::RespectCanCollide] = p.collide;
            if (!p.group.empty() && p.group != "Default") {
                const std::uint64_t holder[2] = { r + 0xB0, p.group.size() };
                const std::uint64_t at = r + 0xA0;
                std::memcpy(params + Offsets::LuaRaycastParams::CollisionGroup, &at, 8);
                io().write_bytes(r + 0xA0, holder, sizeof(holder));
                io().write_bytes(r + 0xB0, p.group.c_str(), p.group.size() + 1);
            }
            const std::uint8_t zero[Offsets::RaycastResult::Size]{};
            io().write_bytes(r, zero, sizeof(zero));
            io().write_bytes(r + 0x40, org, sizeof(org));
            io().write_bytes(r + 0x50, dir, sizeof(dir));
            io().write_bytes(r + 0x60, params, sizeof(params));
            std::uint64_t ret = 0;
            if (!gate::call(fn, self, r, r + 0x40, r + 0x50, &ret, r + 0x60)) {
                failed = true;
                break;
            }
            std::uint8_t out[Offsets::RaycastResult::Size]{};
            io().read_bytes(r, out, sizeof(out));
            if (!out[Offsets::RaycastResult::Hit]) break;
            std::uint64_t ctrl = 0;
            float dist = 0.f;
            std::memcpy(&hit_inst, out + Offsets::RaycastResult::Instance, 8);
            std::memcpy(&ctrl, out + Offsets::RaycastResult::Instance + 8, 8);
            std::memcpy(pos, out + Offsets::RaycastResult::Position, 12);
            std::memcpy(normal, out + Offsets::RaycastResult::Normal, 12);
            std::memcpy(&material, out + Offsets::RaycastResult::Material, 4);
            std::memcpy(&dist, out + Offsets::RaycastResult::Distance, 4);
            if (ctrl) gate::call(module() + Offsets::Alloc::SharedRelease, ctrl, 0, 0, 0, &ret);
            const bool in = listed(hit_inst, p.list);
            if (p.include ? in : !in) {
                hit = true;
                total += dist;
                break;
            }
            const float len = length(dir);
            const float skip = dist + k_step;
            if (len - skip <= 0.f) break;
            const float k = skip / len;
            const float rest = (len - skip) / len;
            for (int i = 0; i < 3; ++i) {
                org[i] += dir[i] * k;
                dir[i] *= rest;
            }
            total += skip;
        }
    }
    if (failed) return luaL_error(L, "Raycast failed: %s", gate::status());
    if (!hit) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 5);
    push_instance(L, hit_inst);
    lua_setfield(L, -2, "Instance");
    push_vector(L, pos[0], pos[1], pos[2]);
    lua_setfield(L, -2, "Position");
    push_vector(L, normal[0], normal[1], normal[2]);
    lua_setfield(L, -2, "Normal");
    lua_pushnumber(L, total);
    lua_setfield(L, -2, "Distance");
    lua_pushinteger(L, material);
    lua_setfield(L, -2, "Material");
    return 1;
}

int l_params(lua_State* L) {
    lua_createtable(L, 0, 6);
    lua_pushstring(L, "Exclude");
    lua_setfield(L, -2, "FilterType");
    lua_createtable(L, 0, 0);
    lua_setfield(L, -2, "FilterDescendantsInstances");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "IgnoreWater");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "RespectCanCollide");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "BruteForceAllSlow");
    lua_pushstring(L, "Default");
    lua_setfield(L, -2, "CollisionGroup");
    return 1;
}
} // namespace

void open(lua_State* L) {
    lua_createtable(L, 0, 1);
    lua_pushcfunction(L, l_params);
    lua_setfield(L, -2, "new");
    lua_setglobal(L, "RaycastParams");
    lua_createtable(L, 0, 1);
    lua_createtable(L, 0, 2);
    lua_pushstring(L, "Exclude");
    lua_setfield(L, -2, "Exclude");
    lua_pushstring(L, "Include");
    lua_setfield(L, -2, "Include");
    lua_setfield(L, -2, "RaycastFilterType");
    lua_setglobal(L, "Enum");
}

bool index(lua_State* L, std::uint64_t inst, const char* key) {
    if (std::strcmp(key, "Raycast") != 0) return false;
    std::string cls;
    if (!read_class(inst, cls) || cls != "Workspace") return false;
    lua_pushcfunction(L, l_raycast);
    return true;
}
} // namespace cheat::luavm::game::ray
