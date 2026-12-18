#include "types.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cmath>
#include <cstdio>
#include <cstring>

namespace cheat::luavm::game {
namespace {
constexpr const char* k_vec2 = "cheat.Vector2";
constexpr const char* k_color = "cheat.Color3";
constexpr const char* k_udim2 = "cheat.UDim2";

struct Vec2 {
    float v[2];
};

struct Color {
    float v[3];
};

struct UDim2 {
    float xs;
    std::int32_t xo;
    float ys;
    std::int32_t yo;
};

Vec2* test2(lua_State* L, int idx) { return static_cast<Vec2*>(luaL_testudata(L, idx, k_vec2)); }

Vec2* check2(lua_State* L, int idx) { return static_cast<Vec2*>(luaL_checkudata(L, idx, k_vec2)); }

float len2(const Vec2* a) { return std::sqrt(a->v[0] * a->v[0] + a->v[1] * a->v[1]); }

int v2_new(lua_State* L) {
    push_vec2(L, (float)luaL_optnumber(L, 1, 0), (float)luaL_optnumber(L, 2, 0));
    return 1;
}

int v2_index(lua_State* L) {
    const Vec2* a = check2(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "X") || !std::strcmp(key, "x")) lua_pushnumber(L, a->v[0]);
    else if (!std::strcmp(key, "Y") || !std::strcmp(key, "y")) lua_pushnumber(L, a->v[1]);
    else if (!std::strcmp(key, "Magnitude")) lua_pushnumber(L, len2(a));
    else if (!std::strcmp(key, "Unit")) {
        const float n = len2(a);
        if (n > 0.f) push_vec2(L, a->v[0] / n, a->v[1] / n);
        else push_vec2(L, 0.f, 0.f);
    } else lua_pushnil(L);
    return 1;
}

int v2_add(lua_State* L) {
    const Vec2* a = check2(L, 1);
    const Vec2* b = check2(L, 2);
    push_vec2(L, a->v[0] + b->v[0], a->v[1] + b->v[1]);
    return 1;
}

int v2_sub(lua_State* L) {
    const Vec2* a = check2(L, 1);
    const Vec2* b = check2(L, 2);
    push_vec2(L, a->v[0] - b->v[0], a->v[1] - b->v[1]);
    return 1;
}

int v2_mul(lua_State* L) {
    const Vec2* a = test2(L, 1);
    const Vec2* b = test2(L, 2);
    if (a && b) {
        push_vec2(L, a->v[0] * b->v[0], a->v[1] * b->v[1]);
    } else {
        const Vec2* v = a ? a : check2(L, 2);
        const float s = (float)luaL_checknumber(L, a ? 2 : 1);
        push_vec2(L, v->v[0] * s, v->v[1] * s);
    }
    return 1;
}

int v2_div(lua_State* L) {
    const Vec2* a = check2(L, 1);
    if (const Vec2* b = test2(L, 2)) {
        push_vec2(L, a->v[0] / b->v[0], a->v[1] / b->v[1]);
    } else {
        const float s = (float)luaL_checknumber(L, 2);
        push_vec2(L, a->v[0] / s, a->v[1] / s);
    }
    return 1;
}

int v2_unm(lua_State* L) {
    const Vec2* a = check2(L, 1);
    push_vec2(L, -a->v[0], -a->v[1]);
    return 1;
}

int v2_eq(lua_State* L) {
    const Vec2* a = test2(L, 1);
    const Vec2* b = test2(L, 2);
    lua_pushboolean(L, a && b && a->v[0] == b->v[0] && a->v[1] == b->v[1]);
    return 1;
}

int v2_tostring(lua_State* L) {
    const Vec2* a = check2(L, 1);
    char text[64];
    std::snprintf(text, sizeof(text), "%g, %g", a->v[0], a->v[1]);
    lua_pushstring(L, text);
    return 1;
}

Color* check_color(lua_State* L, int idx) { return static_cast<Color*>(luaL_checkudata(L, idx, k_color)); }

float clamp01(double v) { return v < 0 ? 0.f : v > 1 ? 1.f : (float)v; }

int c_new(lua_State* L) {
    push_color(L, clamp01(luaL_optnumber(L, 1, 0)), clamp01(luaL_optnumber(L, 2, 0)), clamp01(luaL_optnumber(L, 3, 0)));
    return 1;
}

int c_rgb(lua_State* L) {
    push_color(L, clamp01(luaL_optnumber(L, 1, 0) / 255.0), clamp01(luaL_optnumber(L, 2, 0) / 255.0), clamp01(luaL_optnumber(L, 3, 0) / 255.0));
    return 1;
}

int c_hsv(lua_State* L) {
    const double h = luaL_optnumber(L, 1, 0) * 6.0;
    const double s = luaL_optnumber(L, 2, 0);
    const double v = luaL_optnumber(L, 3, 0);
    const int i = (int)std::floor(h);
    const double f = h - i;
    const double p = v * (1 - s);
    const double q = v * (1 - s * f);
    const double t = v * (1 - s * (1 - f));
    const double rgb[6][3] = { { v, t, p }, { q, v, p }, { p, v, t }, { p, q, v }, { t, p, v }, { v, p, q } };
    const double* c = rgb[((i % 6) + 6) % 6];
    push_color(L, clamp01(c[0]), clamp01(c[1]), clamp01(c[2]));
    return 1;
}

int c_index(lua_State* L) {
    const Color* a = check_color(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "R") || !std::strcmp(key, "r")) lua_pushnumber(L, a->v[0]);
    else if (!std::strcmp(key, "G") || !std::strcmp(key, "g")) lua_pushnumber(L, a->v[1]);
    else if (!std::strcmp(key, "B") || !std::strcmp(key, "b")) lua_pushnumber(L, a->v[2]);
    else lua_pushnil(L);
    return 1;
}

int c_eq(lua_State* L) {
    const Color* a = static_cast<Color*>(luaL_testudata(L, 1, k_color));
    const Color* b = static_cast<Color*>(luaL_testudata(L, 2, k_color));
    lua_pushboolean(L, a && b && a->v[0] == b->v[0] && a->v[1] == b->v[1] && a->v[2] == b->v[2]);
    return 1;
}

int c_tostring(lua_State* L) {
    const Color* a = check_color(L, 1);
    char text[96];
    std::snprintf(text, sizeof(text), "%g, %g, %g", a->v[0], a->v[1], a->v[2]);
    lua_pushstring(L, text);
    return 1;
}

void push_udim2(lua_State* L, float xs, int xo, float ys, int yo) {
    UDim2* u = static_cast<UDim2*>(lua_newuserdatauv(L, sizeof(UDim2), 0));
    u->xs = xs;
    u->xo = xo;
    u->ys = ys;
    u->yo = yo;
    luaL_setmetatable(L, k_udim2);
}

int u_new(lua_State* L) {
    push_udim2(L, (float)luaL_optnumber(L, 1, 0), (int)luaL_optinteger(L, 2, 0), (float)luaL_optnumber(L, 3, 0), (int)luaL_optinteger(L, 4, 0));
    return 1;
}

int u_scale(lua_State* L) {
    push_udim2(L, (float)luaL_optnumber(L, 1, 0), 0, (float)luaL_optnumber(L, 2, 0), 0);
    return 1;
}

int u_offset(lua_State* L) {
    push_udim2(L, 0.f, (int)luaL_optinteger(L, 1, 0), 0.f, (int)luaL_optinteger(L, 2, 0));
    return 1;
}

int u_index(lua_State* L) {
    const UDim2* a = static_cast<UDim2*>(luaL_checkudata(L, 1, k_udim2));
    const char* key = luaL_checkstring(L, 2);
    const bool x = !std::strcmp(key, "X") || !std::strcmp(key, "x");
    const bool y = !std::strcmp(key, "Y") || !std::strcmp(key, "y");
    if (!x && !y) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 2);
    lua_pushnumber(L, x ? a->xs : a->ys);
    lua_setfield(L, -2, "Scale");
    lua_pushinteger(L, x ? a->xo : a->yo);
    lua_setfield(L, -2, "Offset");
    return 1;
}

int u_tostring(lua_State* L) {
    const UDim2* a = static_cast<UDim2*>(luaL_checkudata(L, 1, k_udim2));
    char text[128];
    std::snprintf(text, sizeof(text), "{%g, %d}, {%g, %d}", a->xs, a->xo, a->ys, a->yo);
    lua_pushstring(L, text);
    return 1;
}

void make(lua_State* L, const char* name, const char* global, const luaL_Reg* meta, const luaL_Reg* ctor) {
    luaL_newmetatable(L, name);
    luaL_setfuncs(L, meta, 0);
    lua_pop(L, 1);
    lua_newtable(L);
    luaL_setfuncs(L, ctor, 0);
    lua_setglobal(L, global);
}
} // namespace

void push_vec2(lua_State* L, float x, float y) {
    Vec2* u = static_cast<Vec2*>(lua_newuserdatauv(L, sizeof(Vec2), 0));
    u->v[0] = x;
    u->v[1] = y;
    luaL_setmetatable(L, k_vec2);
}

bool read_vec2(lua_State* L, int idx, float (&out)[2]) {
    const Vec2* a = test2(L, idx);
    if (!a) return false;
    std::memcpy(out, a->v, sizeof(out));
    return true;
}

void push_color(lua_State* L, float r, float g, float b) {
    Color* u = static_cast<Color*>(lua_newuserdatauv(L, sizeof(Color), 0));
    u->v[0] = r;
    u->v[1] = g;
    u->v[2] = b;
    luaL_setmetatable(L, k_color);
}

bool read_color(lua_State* L, int idx, float (&out)[3]) {
    const Color* a = static_cast<Color*>(luaL_testudata(L, idx, k_color));
    if (!a) return false;
    std::memcpy(out, a->v, sizeof(out));
    return true;
}

bool read_udim2(lua_State* L, int idx, std::uint8_t (&out)[16]) {
    const UDim2* a = static_cast<UDim2*>(luaL_testudata(L, idx, k_udim2));
    if (!a) return false;
    std::memcpy(out, a, sizeof(out));
    return true;
}

void open_types(lua_State* L) {
    static const luaL_Reg v2_meta[] = {
        { "__index", v2_index }, { "__add", v2_add }, { "__sub", v2_sub }, { "__mul", v2_mul }, { "__div", v2_div },
        { "__unm", v2_unm }, { "__eq", v2_eq }, { "__tostring", v2_tostring }, { nullptr, nullptr },
    };
    static const luaL_Reg v2_ctor[] = { { "new", v2_new }, { nullptr, nullptr } };
    make(L, k_vec2, "Vector2", v2_meta, v2_ctor);
    lua_getglobal(L, "Vector2");
    push_vec2(L, 0.f, 0.f);
    lua_setfield(L, -2, "zero");
    lua_pop(L, 1);

    static const luaL_Reg c_meta[] = { { "__index", c_index }, { "__eq", c_eq }, { "__tostring", c_tostring }, { nullptr, nullptr } };
    static const luaL_Reg c_ctor[] = { { "new", c_new }, { "fromRGB", c_rgb }, { "fromHSV", c_hsv }, { nullptr, nullptr } };
    make(L, k_color, "Color3", c_meta, c_ctor);

    static const luaL_Reg u_meta[] = { { "__index", u_index }, { "__tostring", u_tostring }, { nullptr, nullptr } };
    static const luaL_Reg u_ctor[] = { { "new", u_new }, { "fromScale", u_scale }, { "fromOffset", u_offset }, { nullptr, nullptr } };
    make(L, k_udim2, "UDim2", u_meta, u_ctor);
}
} // namespace cheat::luavm::game
