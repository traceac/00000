#include "cframe.h"
#include "../look-at/look_at.h"
#include "../vector.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cmath>
#include <cstring>
#include <cstdio>

namespace cheat::luavm::game {
namespace {
constexpr const char* k_mt = "cheat.CFrame";

struct Cf {
    float m[12];
};

Cf* test(lua_State* L, int idx) { return static_cast<Cf*>(luaL_testudata(L, idx, k_mt)); }

Cf* check(lua_State* L, int idx) { return static_cast<Cf*>(luaL_checkudata(L, idx, k_mt)); }

void basis(const float* m, int col, float sign, float* o) {
    o[0] = sign * m[col];
    o[1] = sign * m[3 + col];
    o[2] = sign * m[6 + col];
}

void mul(const float* a, const float* b, float* o) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            o[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
        o[9 + i] = a[i * 3] * b[9] + a[i * 3 + 1] * b[10] + a[i * 3 + 2] * b[11] + a[9 + i];
    }
}

void rot_x(float a, float* m) {
    const float c = std::cos(a);
    const float s = std::sin(a);
    float r[12] = { 1, 0, 0, 0, c, -s, 0, s, c, 0, 0, 0 };
    std::memcpy(m, r, sizeof(r));
}

void rot_y(float a, float* m) {
    const float c = std::cos(a);
    const float s = std::sin(a);
    float r[12] = { c, 0, s, 0, 1, 0, -s, 0, c, 0, 0, 0 };
    std::memcpy(m, r, sizeof(r));
}

void rot_z(float a, float* m) {
    const float c = std::cos(a);
    const float s = std::sin(a);
    float r[12] = { c, -s, 0, s, c, 0, 0, 0, 1, 0, 0, 0 };
    std::memcpy(m, r, sizeof(r));
}

void euler(float x, float y, float z, float* o) {
    float rx[12], ry[12], rz[12], t[12];
    rot_x(x, rx);
    rot_y(y, ry);
    rot_z(z, rz);
    mul(ry, rx, t);
    mul(rz, t, o);
}

void inverse(const float* a, float* o) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) o[i * 3 + j] = a[j * 3 + i];
    const float p[3] = { a[9], a[10], a[11] };
    o[9] = -(o[0] * p[0] + o[1] * p[1] + o[2] * p[2]);
    o[10] = -(o[3] * p[0] + o[4] * p[1] + o[5] * p[2]);
    o[11] = -(o[6] * p[0] + o[7] * p[1] + o[8] * p[2]);
}

int cf_angles(lua_State* L) {
    float m[12];
    euler((float)luaL_optnumber(L, 1, 0), (float)luaL_optnumber(L, 2, 0), (float)luaL_optnumber(L, 3, 0), m);
    push_cframe(L, m);
    return 1;
}

int cf_axis(lua_State* L) {
    float axis[3];
    if (!read_vector(L, 1, axis)) return luaL_error(L, "fromAxisAngle expects a Vector3");
    const float ang = (float)luaL_checknumber(L, 2);
    const float len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    if (len < 1e-8f) {
        float id[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
        push_cframe(L, id);
        return 1;
    }
    const float x = axis[0] / len;
    const float y = axis[1] / len;
    const float z = axis[2] / len;
    const float c = std::cos(ang);
    const float s = std::sin(ang);
    const float t = 1.f - c;
    float m[12] = {
        t * x * x + c, t * x * y - s * z, t * x * z + s * y,
        t * x * y + s * z, t * y * y + c, t * y * z - s * x,
        t * x * z - s * y, t * y * z + s * x, t * z * z + c,
        0, 0, 0,
    };
    push_cframe(L, m);
    return 1;
}

int cf_matrix(lua_State* L) {
    float pos[3]{};
    float right[3]{ 1, 0, 0 };
    float up[3]{ 0, 1, 0 };
    float back[3]{ 0, 0, 1 };
    if (!read_vector(L, 1, pos) || !read_vector(L, 2, right) || !read_vector(L, 3, up)) return luaL_error(L, "fromMatrix expects Vector3 arguments");
    if (lua_isnoneornil(L, 4)) {
        back[0] = right[1] * up[2] - right[2] * up[1];
        back[1] = right[2] * up[0] - right[0] * up[2];
        back[2] = right[0] * up[1] - right[1] * up[0];
    } else if (!read_vector(L, 4, back)) return luaL_error(L, "fromMatrix expects a Vector3");
    float m[12] = { right[0], up[0], back[0], right[1], up[1], back[1], right[2], up[2], back[2], pos[0], pos[1], pos[2] };
    push_cframe(L, m);
    return 1;
}

int cf_inverse(lua_State* L) {
    float m[12];
    float o[12];
    if (!read_cframe(L, 1, m)) return luaL_error(L, "Inverse expects a CFrame");
    inverse(m, o);
    push_cframe(L, o);
    return 1;
}

int cf_to_object(lua_State* L) {
    float a[12];
    float b[12];
    float inv[12];
    float o[12];
    if (!read_cframe(L, 1, a) || !read_cframe(L, 2, b)) return luaL_error(L, "ToObjectSpace expects a CFrame");
    inverse(a, inv);
    mul(inv, b, o);
    push_cframe(L, o);
    return 1;
}

int cf_to_world(lua_State* L) {
    float a[12];
    float b[12];
    float o[12];
    if (!read_cframe(L, 1, a) || !read_cframe(L, 2, b)) return luaL_error(L, "ToWorldSpace expects a CFrame");
    mul(a, b, o);
    push_cframe(L, o);
    return 1;
}

int cf_point_object(lua_State* L) {
    float a[12];
    float v[3];
    float inv[12];
    if (!read_cframe(L, 1, a) || !read_vector(L, 2, v)) return luaL_error(L, "PointToObjectSpace expects a Vector3");
    inverse(a, inv);
    push_vector(L,
        inv[0] * v[0] + inv[1] * v[1] + inv[2] * v[2] + inv[9],
        inv[3] * v[0] + inv[4] * v[1] + inv[5] * v[2] + inv[10],
        inv[6] * v[0] + inv[7] * v[1] + inv[8] * v[2] + inv[11]);
    return 1;
}

int cf_point_world(lua_State* L) {
    float a[12];
    float v[3];
    if (!read_cframe(L, 1, a) || !read_vector(L, 2, v)) return luaL_error(L, "PointToWorldSpace expects a Vector3");
    push_vector(L,
        a[0] * v[0] + a[1] * v[1] + a[2] * v[2] + a[9],
        a[3] * v[0] + a[4] * v[1] + a[5] * v[2] + a[10],
        a[6] * v[0] + a[7] * v[1] + a[8] * v[2] + a[11]);
    return 1;
}

int cf_lerp(lua_State* L) {
    float a[12];
    float b[12];
    if (!read_cframe(L, 1, a) || !read_cframe(L, 2, b)) return luaL_error(L, "Lerp expects a CFrame");
    const float t = (float)luaL_checknumber(L, 3);
    float r[3] = { a[0] + (b[0] - a[0]) * t, a[3] + (b[3] - a[3]) * t, a[6] + (b[6] - a[6]) * t };
    float u[3] = { a[1] + (b[1] - a[1]) * t, a[4] + (b[4] - a[4]) * t, a[7] + (b[7] - a[7]) * t };
    auto norm = [](float* v) {
        const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (n > 1e-8f) { v[0] /= n; v[1] /= n; v[2] /= n; }
    };
    norm(r);
    const float d = r[0] * u[0] + r[1] * u[1] + r[2] * u[2];
    u[0] -= r[0] * d;
    u[1] -= r[1] * d;
    u[2] -= r[2] * d;
    norm(u);
    const float back[3] = { r[1] * u[2] - r[2] * u[1], r[2] * u[0] - r[0] * u[2], r[0] * u[1] - r[1] * u[0] };
    float m[12] = {
        r[0], u[0], back[0], r[1], u[1], back[1], r[2], u[2], back[2],
        a[9] + (b[9] - a[9]) * t, a[10] + (b[10] - a[10]) * t, a[11] + (b[11] - a[11]) * t,
    };
    push_cframe(L, m);
    return 1;
}

int cf_components(lua_State* L) {
    float m[12];
    if (!read_cframe(L, 1, m)) return luaL_error(L, "GetComponents expects a CFrame");
    lua_pushnumber(L, m[9]);
    lua_pushnumber(L, m[10]);
    lua_pushnumber(L, m[11]);
    for (int i = 0; i < 9; ++i) lua_pushnumber(L, m[i]);
    return 12;
}

int cf_add(lua_State* L) {
    float m[12];
    float v[3];
    const bool left = read_cframe(L, 1, m);
    if (left && read_vector(L, 2, v)) {
        m[9] += v[0];
        m[10] += v[1];
        m[11] += v[2];
        push_cframe(L, m);
        return 1;
    }
    if (read_cframe(L, 2, m) && read_vector(L, 1, v)) {
        m[9] += v[0];
        m[10] += v[1];
        m[11] += v[2];
        push_cframe(L, m);
        return 1;
    }
    return luaL_error(L, "CFrame + Vector3 expected");
}

int cf_index(lua_State* L) {
    const Cf* a = check(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "X") || !std::strcmp(key, "x")) lua_pushnumber(L, a->m[9]);
    else if (!std::strcmp(key, "Y") || !std::strcmp(key, "y")) lua_pushnumber(L, a->m[10]);
    else if (!std::strcmp(key, "Z") || !std::strcmp(key, "z")) lua_pushnumber(L, a->m[11]);
    else if (!std::strcmp(key, "Position") || !std::strcmp(key, "p")) push_vector(L, a->m[9], a->m[10], a->m[11]);
    else if (!std::strcmp(key, "RightVector") || !std::strcmp(key, "UpVector") || !std::strcmp(key, "LookVector")) {
        const bool right = key[0] == 'R';
        const bool up = key[0] == 'U';
        float v[3];
        basis(a->m, right ? 0 : up ? 1 : 2, right || up ? 1.f : -1.f, v);
        push_vector(L, v[0], v[1], v[2]);
    } else if (!std::strcmp(key, "Inverse")) lua_pushcfunction(L, cf_inverse);
    else if (!std::strcmp(key, "ToObjectSpace")) lua_pushcfunction(L, cf_to_object);
    else if (!std::strcmp(key, "ToWorldSpace")) lua_pushcfunction(L, cf_to_world);
    else if (!std::strcmp(key, "PointToObjectSpace")) lua_pushcfunction(L, cf_point_object);
    else if (!std::strcmp(key, "PointToWorldSpace")) lua_pushcfunction(L, cf_point_world);
    else if (!std::strcmp(key, "Lerp")) lua_pushcfunction(L, cf_lerp);
    else if (!std::strcmp(key, "GetComponents")) lua_pushcfunction(L, cf_components);
    else lua_pushnil(L);
    return 1;
}

int cf_mul(lua_State* L) {
    float a[12];
    if (!read_cframe(L, 1, a)) return luaL_error(L, "CFrame expected");
    float v[3];
    if (read_vector(L, 2, v)) {
        push_vector(L,
            a[0] * v[0] + a[1] * v[1] + a[2] * v[2] + a[9],
            a[3] * v[0] + a[4] * v[1] + a[5] * v[2] + a[10],
            a[6] * v[0] + a[7] * v[1] + a[8] * v[2] + a[11]);
        return 1;
    }
    float b[12];
    if (!read_cframe(L, 2, b)) return luaL_error(L, "CFrame * expects a CFrame or a Vector3");
    float o[12]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            o[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
        o[9 + i] = a[i * 3] * b[9] + a[i * 3 + 1] * b[10] + a[i * 3 + 2] * b[11] + a[9 + i];
    }
    push_cframe(L, o);
    return 1;
}

int cf_tostring(lua_State* L) {
    const Cf* a = check(L, 1);
    char text[96];
    std::snprintf(text, sizeof(text), "%g, %g, %g", a->m[9], a->m[10], a->m[11]);
    lua_pushstring(L, text);
    return 1;
}

int cf_new(lua_State* L) {
    float m[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    const int n = lua_gettop(L);
    if (n == 1) {
        float v[3];
        if (!read_vector(L, 1, v)) return luaL_error(L, "CFrame.new expects a Vector3 or 3 numbers");
        m[9] = v[0];
        m[10] = v[1];
        m[11] = v[2];
    } else if (n >= 3) {
        m[9] = (float)luaL_checknumber(L, 1);
        m[10] = (float)luaL_checknumber(L, 2);
        m[11] = (float)luaL_checknumber(L, 3);
    }
    push_cframe(L, m);
    return 1;
}
} // namespace

void push_cframe(lua_State* L, const float (&m)[12]) {
    Cf* u = static_cast<Cf*>(lua_newuserdatauv(L, sizeof(Cf), 0));
    std::memcpy(u->m, m, sizeof(u->m));
    luaL_setmetatable(L, k_mt);
}

bool read_cframe(lua_State* L, int idx, float (&m)[12]) {
    const Cf* a = test(L, idx);
    if (!a) return false;
    std::memcpy(m, a->m, sizeof(m));
    return true;
}

void open_cframe(lua_State* L) {
    static const luaL_Reg meta[] = {
        { "__index", cf_index }, { "__mul", cf_mul }, { "__add", cf_add }, { "__tostring", cf_tostring }, { nullptr, nullptr },
    };
    luaL_newmetatable(L, k_mt);
    luaL_setfuncs(L, meta, 0);
    lua_pop(L, 1);
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, cf_new);
    lua_setfield(L, -2, "new");
    lua_pushcfunction(L, look_at);
    lua_setfield(L, -2, "lookAt");
    lua_pushcfunction(L, cf_angles);
    lua_setfield(L, -2, "Angles");
    lua_pushcfunction(L, cf_angles);
    lua_setfield(L, -2, "fromEulerAnglesXYZ");
    lua_pushcfunction(L, cf_axis);
    lua_setfield(L, -2, "fromAxisAngle");
    lua_pushcfunction(L, cf_matrix);
    lua_setfield(L, -2, "fromMatrix");
    float id[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    push_cframe(L, id);
    lua_setfield(L, -2, "identity");
    lua_setglobal(L, "CFrame");
}
} // namespace cheat::luavm::game
