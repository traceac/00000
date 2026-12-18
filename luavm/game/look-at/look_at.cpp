#include "look_at.h"
#include "../cframe/cframe.h"
#include "../vector.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cmath>

namespace cheat::luavm::game {
int look_at(lua_State* L) {
    float at[3];
    float to[3];
    float up[3] = { 0.f, 1.f, 0.f };
    if (!read_vector(L, 1, at) || !read_vector(L, 2, to)) return luaL_error(L, "CFrame.lookAt expects Vector3 arguments");
    if (!lua_isnoneornil(L, 3) && !read_vector(L, 3, up)) return luaL_error(L, "CFrame.lookAt expects a Vector3 up vector");
    auto cross = [](const float* a, const float* b, float* o) {
        o[0] = a[1] * b[2] - a[2] * b[1];
        o[1] = a[2] * b[0] - a[0] * b[2];
        o[2] = a[0] * b[1] - a[1] * b[0];
    };
    auto len = [](const float* a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); };
    float m[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, at[0], at[1], at[2] };
    float f[3] = { to[0] - at[0], to[1] - at[1], to[2] - at[2] };
    const float fl = len(f);
    if (fl < 1e-6f) {
        push_cframe(L, m);
        return 1;
    }
    for (float& x : f) x /= fl;
    float r[3];
    cross(f, up, r);
    float rl = len(r);
    if (rl < 1e-6f) {
        const float ax = std::fabs(f[0]);
        const float ay = std::fabs(f[1]);
        const float az = std::fabs(f[2]);
        float side[3] = { 0.f, 0.f, 0.f };
        side[ax <= ay && ax <= az ? 0 : ay <= az ? 1 : 2] = 1.f;
        cross(f, side, r);
        rl = len(r);
    }
    for (float& x : r) x /= rl;
    float u[3];
    cross(r, f, u);
    for (int i = 0; i < 3; ++i) {
        m[i * 3] = r[i];
        m[i * 3 + 1] = u[i];
        m[i * 3 + 2] = -f[i];
    }
    push_cframe(L, m);
    return 1;
}
} // namespace cheat::luavm::game
