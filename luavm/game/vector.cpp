#include "vector.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cmath>
#include <cstdio>
#include <cstring>

namespace cheat::luavm::game {
namespace {
constexpr const char* k_mt = "cheat.Vector3";

struct Vec {
    float v[3];
};

Vec* test(lua_State* L, int idx) { return static_cast<Vec*>(luaL_testudata(L, idx, k_mt)); }

Vec* check(lua_State* L, int idx) { return static_cast<Vec*>(luaL_checkudata(L, idx, k_mt)); }

float length(const Vec* a) { return std::sqrt(a->v[0] * a->v[0] + a->v[1] * a->v[1] + a->v[2] * a->v[2]); }

int v_new(lua_State* L) {
    push_vector(L, (float)luaL_optnumber(L, 1, 0), (float)luaL_optnumber(L, 2, 0), (float)luaL_optnumber(L, 3, 0));
    return 1;
}

int v_index(lua_State* L) {
    const Vec* a = check(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "X") || !std::strcmp(key, "x")) lua_pushnumber(L, a->v[0]);
    else if (!std::strcmp(key, "Y") || !std::strcmp(key, "y")) lua_pushnumber(L, a->v[1]);
    else if (!std::strcmp(key, "Z") || !std::strcmp(key, "z")) lua_pushnumber(L, a->v[2]);
    else if (!std::strcmp(key, "Magnitude")) lua_pushnumber(L, length(a));
    else if (!std::strcmp(key, "Unit")) {
        const float n = length(a);
        if (n > 0.f) push_vector(L, a->v[0] / n, a->v[1] / n, a->v[2] / n);
        else push_vector(L, 0.f, 0.f, 0.f);
    } else if (!std::strcmp(key, "Dot")) lua_pushcfunction(L, [](lua_State* L) -> int {
        const Vec* a = check(L, 1);
        const Vec* b = check(L, 2);
        lua_pushnumber(L, a->v[0] * b->v[0] + a->v[1] * b->v[1] + a->v[2] * b->v[2]);
        return 1;
    });
    else if (!std::strcmp(key, "Cross")) lua_pushcfunction(L, [](lua_State* L) -> int {
        const Vec* a = check(L, 1);
        const Vec* b = check(L, 2);
        push_vector(L, a->v[1] * b->v[2] - a->v[2] * b->v[1], a->v[2] * b->v[0] - a->v[0] * b->v[2], a->v[0] * b->v[1] - a->v[1] * b->v[0]);
        return 1;
    });
    else if (!std::strcmp(key, "Lerp")) lua_pushcfunction(L, [](lua_State* L) -> int {
        const Vec* a = check(L, 1);
        const Vec* b = check(L, 2);
        const float t = (float)luaL_checknumber(L, 3);
        push_vector(L, a->v[0] + (b->v[0] - a->v[0]) * t, a->v[1] + (b->v[1] - a->v[1]) * t, a->v[2] + (b->v[2] - a->v[2]) * t);
        return 1;
    });
    else if (!std::strcmp(key, "Angle")) lua_pushcfunction(L, [](lua_State* L) -> int {
        const Vec* a = check(L, 1);
        const Vec* b = check(L, 2);
        const float la = length(a);
        const float lb = length(b);
        float c = la > 0.f && lb > 0.f ? (a->v[0] * b->v[0] + a->v[1] * b->v[1] + a->v[2] * b->v[2]) / (la * lb) : 1.f;
        if (c > 1.f) c = 1.f;
        if (c < -1.f) c = -1.f;
        lua_pushnumber(L, std::acos(c));
        return 1;
    });
    else if (!std::strcmp(key, "Min")) lua_pushcfunction(L, [](lua_State* L) -> int {
        const Vec* a = check(L, 1);
        const Vec* b = check(L, 2);
        push_vector(L, std::fmin(a->v[0], b->v[0]), std::fmin(a->v[1], b->v[1]), std::fmin(a->v[2], b->v[2]));
        return 1;
    });
    else if (!std::strcmp(key, "Max")) lua_pushcfunction(L, [](lua_State* L) -> int {
        const Vec* a = check(L, 1);
        const Vec* b = check(L, 2);
        push_vector(L, std::fmax(a->v[0], b->v[0]), std::fmax(a->v[1], b->v[1]), std::fmax(a->v[2], b->v[2]));
        return 1;
    });
    else if (!std::strcmp(key, "Floor") || !std::strcmp(key, "Ceil") || !std::strcmp(key, "Abs")) {
        const bool fl = key[0] == 'F' && key[1] == 'l';
        const bool ce = key[0] == 'C';
        lua_pushinteger(L, fl ? 0 : ce ? 1 : 2);
        lua_pushcclosure(L, [](lua_State* L) -> int {
            const Vec* a = check(L, 1);
            const int mode = (int)lua_tointeger(L, lua_upvalueindex(1));
            auto f = [&](float x) { return mode == 0 ? std::floor(x) : mode == 1 ? std::ceil(x) : std::fabs(x); };
            push_vector(L, (float)f(a->v[0]), (float)f(a->v[1]), (float)f(a->v[2]));
            return 1;
        }, 1);
    } else lua_pushnil(L);
    return 1;
}

int v_add(lua_State* L) {
    const Vec* a = check(L, 1);
    const Vec* b = check(L, 2);
    push_vector(L, a->v[0] + b->v[0], a->v[1] + b->v[1], a->v[2] + b->v[2]);
    return 1;
}

int v_sub(lua_State* L) {
    const Vec* a = check(L, 1);
    const Vec* b = check(L, 2);
    push_vector(L, a->v[0] - b->v[0], a->v[1] - b->v[1], a->v[2] - b->v[2]);
    return 1;
}

int v_mul(lua_State* L) {
    const Vec* a = test(L, 1);
    const Vec* b = test(L, 2);
    if (a && b) {
        push_vector(L, a->v[0] * b->v[0], a->v[1] * b->v[1], a->v[2] * b->v[2]);
    } else {
        const Vec* v = a ? a : check(L, 2);
        const float s = (float)luaL_checknumber(L, a ? 2 : 1);
        push_vector(L, v->v[0] * s, v->v[1] * s, v->v[2] * s);
    }
    return 1;
}

int v_div(lua_State* L) {
    const Vec* a = check(L, 1);
    if (const Vec* b = test(L, 2)) {
        push_vector(L, a->v[0] / b->v[0], a->v[1] / b->v[1], a->v[2] / b->v[2]);
    } else {
        const float s = (float)luaL_checknumber(L, 2);
        push_vector(L, a->v[0] / s, a->v[1] / s, a->v[2] / s);
    }
    return 1;
}

int v_unm(lua_State* L) {
    const Vec* a = check(L, 1);
    push_vector(L, -a->v[0], -a->v[1], -a->v[2]);
    return 1;
}

int v_eq(lua_State* L) {
    const Vec* a = test(L, 1);
    const Vec* b = test(L, 2);
    lua_pushboolean(L, a && b && a->v[0] == b->v[0] && a->v[1] == b->v[1] && a->v[2] == b->v[2]);
    return 1;
}

int v_tostring(lua_State* L) {
    const Vec* a = check(L, 1);
    char text[96];
    std::snprintf(text, sizeof(text), "%g, %g, %g", a->v[0], a->v[1], a->v[2]);
    lua_pushstring(L, text);
    return 1;
}
} // namespace

void push_vector(lua_State* L, float x, float y, float z) {
    Vec* u = static_cast<Vec*>(lua_newuserdatauv(L, sizeof(Vec), 0));
    u->v[0] = x;
    u->v[1] = y;
    u->v[2] = z;
    luaL_setmetatable(L, k_mt);
}

bool read_vector(lua_State* L, int idx, float (&out)[3]) {
    const Vec* a = test(L, idx);
    if (!a) return false;
    std::memcpy(out, a->v, sizeof(out));
    return true;
}

void open_vector(lua_State* L) {
    static const luaL_Reg meta[] = {
        { "__index", v_index }, { "__add", v_add }, { "__sub", v_sub }, { "__mul", v_mul }, { "__div", v_div },
        { "__unm", v_unm }, { "__eq", v_eq }, { "__tostring", v_tostring }, { nullptr, nullptr },
    };
    luaL_newmetatable(L, k_mt);
    luaL_setfuncs(L, meta, 0);
    lua_pop(L, 1);
    lua_createtable(L, 0, 3);
    lua_pushcfunction(L, v_new);
    lua_setfield(L, -2, "new");
    push_vector(L, 0.f, 0.f, 0.f);
    lua_setfield(L, -2, "zero");
    push_vector(L, 1.f, 1.f, 1.f);
    lua_setfield(L, -2, "one");
    lua_setglobal(L, "Vector3");
}
} // namespace cheat::luavm::game
