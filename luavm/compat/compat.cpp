#include "compat.h"
#include "../core/link.h"
#include "../core/vm.h"
#include "../gc/gc.h"
#include "../game/index_hook.h"
#include "../game/instance.h"
#include "../game/object.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lfunc.h"
#include "lgc.h"
#include "lobject.h"
#include "lopcodes.h"
#include "lstate.h"
}

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace cheat::luavm::compat {
namespace {
constexpr const char* k_namecall = "cheat.namecall";
constexpr const char* k_genv = "cheat.genv";

int bit_u32(lua_State* L, int idx, std::uint32_t& out) {
    lua_Integer n = 0;
    if (lua_isinteger(L, idx)) n = lua_tointeger(L, idx);
    else if (lua_isnumber(L, idx)) n = (lua_Integer)lua_tonumber(L, idx);
    else return luaL_error(L, "bit32 expected a number");
    out = (std::uint32_t)(std::uint64_t)n;
    return 0;
}

int bit_shift(lua_State* L, int idx, int& out) {
    lua_Integer n = luaL_checkinteger(L, idx);
    if (n > 63 || n < -63) n = n > 0 ? 63 : -63;
    out = (int)n;
    return 0;
}

int l_band(lua_State* L) {
    int n = lua_gettop(L);
    std::uint32_t r = 0xffffffffu;
    for (int i = 1; i <= n; ++i) {
        std::uint32_t v = 0;
        bit_u32(L, i, v);
        r &= v;
    }
    lua_pushinteger(L, r);
    return 1;
}

int l_bor(lua_State* L) {
    int n = lua_gettop(L);
    std::uint32_t r = 0;
    for (int i = 1; i <= n; ++i) {
        std::uint32_t v = 0;
        bit_u32(L, i, v);
        r |= v;
    }
    lua_pushinteger(L, r);
    return 1;
}

int l_bxor(lua_State* L) {
    int n = lua_gettop(L);
    std::uint32_t r = 0;
    for (int i = 1; i <= n; ++i) {
        std::uint32_t v = 0;
        bit_u32(L, i, v);
        r ^= v;
    }
    lua_pushinteger(L, r);
    return 1;
}

int l_bnot(lua_State* L) {
    std::uint32_t v = 0;
    bit_u32(L, 1, v);
    lua_pushinteger(L, (lua_Integer)(std::uint32_t)~v);
    return 1;
}

int l_btest(lua_State* L) {
    l_band(L);
    lua_pushboolean(L, lua_tointeger(L, -1) != 0);
    return 1;
}

std::uint32_t shifted(std::uint32_t x, int n, bool arith) {
    if (n >= 32 || n <= -32) {
        if (!arith) return 0;
        return (n > 0 && (std::int32_t)x < 0) ? 0xffffffffu : 0;
    }
    if (n >= 0) {
        if (arith) return (std::uint32_t)((std::int32_t)x >> n);
        return x >> n;
    }
    return x << (-n);
}

int l_lshift(lua_State* L) {
    std::uint32_t x = 0;
    int n = 0;
    bit_u32(L, 1, x);
    bit_shift(L, 2, n);
    lua_pushinteger(L, shifted(x, -n, false));
    return 1;
}

int l_rshift(lua_State* L) {
    std::uint32_t x = 0;
    int n = 0;
    bit_u32(L, 1, x);
    bit_shift(L, 2, n);
    lua_pushinteger(L, shifted(x, n, false));
    return 1;
}

int l_arshift(lua_State* L) {
    std::uint32_t x = 0;
    int n = 0;
    bit_u32(L, 1, x);
    bit_shift(L, 2, n);
    lua_pushinteger(L, shifted(x, n, true));
    return 1;
}

int l_extract(lua_State* L) {
    std::uint32_t x = 0;
    bit_u32(L, 1, x);
    int f = (int)luaL_checkinteger(L, 2);
    int w = (int)luaL_optinteger(L, 3, 1);
    if (f < 0 || w <= 0 || f + w > 32) return luaL_error(L, "bit32 field out of range");
    std::uint32_t mask = w == 32 ? 0xffffffffu : ((1u << w) - 1u);
    lua_pushinteger(L, (x >> f) & mask);
    return 1;
}

int l_replace(lua_State* L) {
    std::uint32_t x = 0;
    std::uint32_t v = 0;
    bit_u32(L, 1, x);
    bit_u32(L, 2, v);
    int f = (int)luaL_checkinteger(L, 3);
    int w = (int)luaL_optinteger(L, 4, 1);
    if (f < 0 || w <= 0 || f + w > 32) return luaL_error(L, "bit32 field out of range");
    std::uint32_t m = w == 32 ? 0xffffffffu : ((1u << w) - 1u) << f;
    lua_pushinteger(L, (x & ~m) | ((v << f) & m));
    return 1;
}

int l_countlz(lua_State* L) {
    std::uint32_t x = 0;
    bit_u32(L, 1, x);
    int n = 0;
    if (x == 0) n = 32;
    else while ((x & 0x80000000u) == 0) { n += 1; x <<= 1; }
    lua_pushinteger(L, n);
    return 1;
}

int l_countrz(lua_State* L) {
    std::uint32_t x = 0;
    bit_u32(L, 1, x);
    int n = 0;
    if (x == 0) n = 32;
    else while ((x & 1u) == 0) { n += 1; x >>= 1; }
    lua_pushinteger(L, n);
    return 1;
}

int l_byteswap(lua_State* L) {
    std::uint32_t x = 0;
    bit_u32(L, 1, x);
    x = (x >> 24) | ((x >> 8) & 0xff00u) | ((x << 8) & 0xff0000u) | (x << 24);
    lua_pushinteger(L, x);
    return 1;
}

int l_split(lua_State* L) {
    std::size_t n = 0;
    std::size_t sn = 0;
    const char* s = luaL_checklstring(L, 1, &n);
    const char* sep = luaL_optlstring(L, 2, ",", &sn);
    lua_newtable(L);
    int i = 1;
    if (sn == 0) {
        for (std::size_t k = 0; k < n; ++k) {
            lua_pushlstring(L, s + k, 1);
            lua_rawseti(L, -2, i++);
        }
        return 1;
    }
    std::size_t at = 0;
    while (at <= n) {
        const char* hit = nullptr;
        if (at < n) {
            for (std::size_t k = at; k + sn <= n; ++k) {
                if (std::memcmp(s + k, sep, sn) == 0) { hit = s + k; break; }
            }
        }
        std::size_t len = hit ? (std::size_t)(hit - (s + at)) : n - at;
        lua_pushlstring(L, s + at, len);
        lua_rawseti(L, -2, i++);
        if (!hit) break;
        at = (std::size_t)(hit - s) + sn;
    }
    return 1;
}

int l_find(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    int i = (int)luaL_optinteger(L, 3, 1);
    if (i < 1) i = 1;
    lua_len(L, 1);
    int n = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    for (; i <= n; ++i) {
        lua_rawgeti(L, 1, i);
        if (lua_rawequal(L, -1, 2)) {
            lua_pop(L, 1);
            lua_pushinteger(L, i);
            return 1;
        }
        lua_pop(L, 1);
    }
    lua_pushnil(L);
    return 1;
}

int l_create(lua_State* L) {
    int n = (int)luaL_checkinteger(L, 1);
    if (n < 0) n = 0;
    lua_createtable(L, n, 0);
    if (!lua_isnoneornil(L, 2)) {
        for (int i = 1; i <= n; ++i) {
            lua_pushvalue(L, 2);
            lua_rawseti(L, -2, i);
        }
    }
    return 1;
}

int l_clear(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_newtable(L);
    int n = 0;
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {
        lua_pop(L, 1);
        lua_pushvalue(L, -1);
        lua_rawseti(L, 2, ++n);
    }
    for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, 2, i);
        lua_pushnil(L);
        lua_rawset(L, 1);
    }
    return 0;
}

int l_clamp(lua_State* L) {
    double n = luaL_checknumber(L, 1);
    double a = luaL_checknumber(L, 2);
    double b = luaL_checknumber(L, 3);
    if (n < a) n = a;
    if (n > b) n = b;
    lua_pushnumber(L, n);
    return 1;
}

int l_round(lua_State* L) {
    lua_pushnumber(L, std::round(luaL_checknumber(L, 1)));
    return 1;
}

int l_sign(lua_State* L) {
    double n = luaL_checknumber(L, 1);
    double s = 0;
    if (n > 0) s = 1;
    else if (n < 0) s = -1;
    else s = n;
    lua_pushnumber(L, s);
    return 1;
}

struct Node {
    int kind = 0;
    bool b = false;
    double n = 0;
    std::string s;
    std::map<std::string, Node> kids;
};

Node g_genv;
std::mutex g_mu;

struct Path {
    std::vector<std::string> keys;
};

Node* walk(Node& root, const std::vector<std::string>& keys, bool make) {
    Node* cur = &root;
    for (const std::string& k : keys) {
        auto it = cur->kids.find(k);
        if (it == cur->kids.end()) {
            if (!make) return nullptr;
            Node neu;
            neu.kind = 4;
            it = cur->kids.emplace(k, std::move(neu)).first;
        } else if (it->second.kind != 4) return nullptr;
        cur = &it->second;
    }
    return cur;
}

int dump_fn(lua_State*, const void* p, std::size_t sz, void* ud) {
    static_cast<std::string*>(ud)->append(static_cast<const char*>(p), sz);
    return 0;
}

bool fill_node(lua_State* L, int idx, Node& slot) {
    slot = Node();
    idx = lua_absindex(L, idx);
    int t = lua_type(L, idx);
    if (t == LUA_TNIL) return true;
    if (t == LUA_TBOOLEAN) { slot.kind = 1; slot.b = lua_toboolean(L, idx) != 0; return true; }
    if (t == LUA_TNUMBER) { slot.kind = 2; slot.n = lua_tonumber(L, idx); return true; }
    if (t == LUA_TSTRING) {
        std::size_t n = 0;
        const char* s = lua_tolstring(L, idx, &n);
        slot.kind = 3;
        slot.s.assign(s, n);
        return true;
    }
    if (t == LUA_TFUNCTION) {
        if (lua_iscfunction(L, idx)) return false;
        lua_pushvalue(L, idx);
        slot.kind = 5;
        int rc = lua_dump(L, dump_fn, &slot.s, 0);
        lua_pop(L, 1);
        if (rc != 0) { slot = Node(); return false; }
        return true;
    }
    if (Path* gp = static_cast<Path*>(luaL_testudata(L, idx, k_genv))) {
        std::lock_guard<std::mutex> lock(g_mu);
        Node* n = walk(g_genv, gp->keys, false);
        if (n) slot = *n;
        else slot.kind = 4;
        return true;
    }
    if (t != LUA_TTABLE) return false;
    slot.kind = 4;
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING) {
            std::size_t n = 0;
            const char* s = lua_tolstring(L, -2, &n);
            Node child;
            if (!fill_node(L, -1, child)) { lua_pop(L, 2); return false; }
            slot.kids[std::string(s, n)] = std::move(child);
        }
        lua_pop(L, 1);
    }
    return true;
}

void push_node(lua_State* L, const Node& node, const std::vector<std::string>& keys);

int l_genv_index(lua_State* L) {
    Path* p = static_cast<Path*>(luaL_checkudata(L, 1, k_genv));
    std::string key = luaL_checkstring(L, 2);
    Node snap;
    std::vector<std::string> next;
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        Node* cur = walk(g_genv, p->keys, false);
        if (cur) {
            auto it = cur->kids.find(key);
            if (it != cur->kids.end() && it->second.kind != 0) {
                snap = it->second;
                next = p->keys;
                next.push_back(key);
                found = true;
            }
        }
    }
    if (!found) { lua_pushnil(L); return 1; }
    push_node(L, snap, next);
    return 1;
}

int l_genv_newindex(lua_State* L) {
    Path* p = static_cast<Path*>(luaL_checkudata(L, 1, k_genv));
    std::string key = luaL_checkstring(L, 2);
    std::vector<std::string> path = p->keys;
    Node slot;
    if (!fill_node(L, 3, slot)) return luaL_error(L, "getgenv cannot store that value");
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        Node* cur = walk(g_genv, path, true);
        if (cur) {
            cur->kids[std::move(key)] = std::move(slot);
            ok = true;
        }
    }
    if (!ok) return luaL_error(L, "getgenv path is not a table");
    return 0;
}

void push_node(lua_State* L, const Node& node, const std::vector<std::string>& keys) {
    if (node.kind == 1) lua_pushboolean(L, node.b);
    else if (node.kind == 2) lua_pushnumber(L, node.n);
    else if (node.kind == 3) lua_pushlstring(L, node.s.data(), node.s.size());
    else if (node.kind == 5) {
        if (luaL_loadbufferx(L, node.s.data(), node.s.size(), "=genv", "b") != 0) lua_pushnil(L);
    } else if (node.kind == 4) {
        Path* np = static_cast<Path*>(lua_newuserdatauv(L, sizeof(Path), 0));
        new (np) Path();
        np->keys = keys;
        luaL_setmetatable(L, k_genv);
    } else lua_pushnil(L);
}

int l_genv_gc(lua_State* L) {
    Path* p = static_cast<Path*>(luaL_checkudata(L, 1, k_genv));
    p->~Path();
    return 0;
}

int l_genv_pairs(lua_State* L) {
    Path* p = static_cast<Path*>(luaL_checkudata(L, 1, k_genv));
    std::vector<std::string> base = p->keys;
    std::map<std::string, Node> kids;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        Node* cur = walk(g_genv, base, false);
        if (cur) kids = cur->kids;
    }
    lua_newtable(L);
    for (auto& it : kids) {
        if (it.second.kind == 0) continue;
        lua_pushlstring(L, it.first.data(), it.first.size());
        std::vector<std::string> next = base;
        next.push_back(it.first);
        push_node(L, it.second, next);
        lua_rawset(L, -3);
    }
    lua_getglobal(L, "next");
    lua_insert(L, -2);
    lua_pushnil(L);
    return 3;
}

void push_genv(lua_State* L) {
    if (luaL_newmetatable(L, k_genv)) {
        lua_pushcfunction(L, l_genv_index);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, l_genv_newindex);
        lua_setfield(L, -2, "__newindex");
        lua_pushcfunction(L, l_genv_pairs);
        lua_setfield(L, -2, "__pairs");
        lua_pushcfunction(L, l_genv_gc);
        lua_setfield(L, -2, "__gc");
    }
    lua_pop(L, 1);
    Path* p = static_cast<Path*>(lua_newuserdatauv(L, sizeof(Path), 0));
    new (p) Path();
    luaL_setmetatable(L, k_genv);
}

int l_getgenv(lua_State* L) {
    push_genv(L);
    return 1;
}

int l_getrenv(lua_State* L) {
    lua_pushglobaltable(L);
    return 1;
}

int env_slot(lua_State* L, int fidx) {
    for (int i = 1;; ++i) {
        const char* name = lua_getupvalue(L, fidx, i);
        if (!name) return 0;
        if (std::strcmp(name, "_ENV") == 0) return i;
        lua_pop(L, 1);
    }
}

int l_getfenv(lua_State* L) {
    if (lua_isfunction(L, 1)) {
        if (!env_slot(L, 1)) lua_pushglobaltable(L);
        return 1;
    }
    int level = (int)luaL_optinteger(L, 1, 1);
    lua_Debug ar;
    if (level < 0 || !lua_getstack(L, level, &ar) || !lua_getinfo(L, "f", &ar)) {
        lua_pushglobaltable(L);
        return 1;
    }
    if (!env_slot(L, -1)) {
        lua_pop(L, 1);
        lua_pushglobaltable(L);
    }
    return 1;
}

int l_setfenv(lua_State* L) {
    luaL_checktype(L, 2, LUA_TTABLE);
    int fidx = 1;
    if (!lua_isfunction(L, 1)) {
        int level = (int)luaL_checkinteger(L, 1);
        lua_Debug ar;
        if (!lua_getstack(L, level, &ar) || !lua_getinfo(L, "f", &ar)) return luaL_error(L, "setfenv level out of range");
        fidx = lua_gettop(L);
    }
    int slot = env_slot(L, fidx);
    if (!slot) return luaL_error(L, "setfenv target has no environment");
    lua_pop(L, 1);
    // _ENV is one upvalue shared by every closure of the chunk, so give the target its own
    luaL_loadstring(L, "local e = ... return function() return e end");
    lua_pushvalue(L, 2);
    lua_call(L, 1, 1);
    lua_upvaluejoin(L, fidx, slot, -1, 1);
    lua_pushvalue(L, fidx);
    return 1;
}

int l_checkcaller(lua_State* L) {
    lua_pushboolean(L, 1);
    return 1;
}

int l_newcclosure(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    lua_pushcclosure(L, [](lua_State* L) {
        int n = lua_gettop(L);
        lua_pushvalue(L, lua_upvalueindex(1));
        lua_insert(L, 1);
        lua_call(L, n, LUA_MULTRET);
        return lua_gettop(L);
    }, 1);
    return 1;
}

int l_getrawmetatable(lua_State* L) {
    luaL_checkany(L, 1);
    if (!lua_getmetatable(L, 1)) lua_pushnil(L);
    return 1;
}

int l_index_wrap(lua_State* L) {
    if (lua_type(L, 2) == LUA_TSTRING) {
        lua_pushvalue(L, 2);
        lua_setfield(L, LUA_REGISTRYINDEX, k_namecall);
    }
    int n = lua_gettop(L);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, n, LUA_MULTRET);
    return lua_gettop(L);
}

int l_hookmetamethod(lua_State* L) {
    luaL_checkany(L, 1);
    const char* name = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    if (!lua_getmetatable(L, 1)) return luaL_error(L, "hookmetamethod target has no metatable");
    lua_getfield(L, -1, name);
    if (std::strcmp(name, "__index") == 0 || std::strcmp(name, "__namecall") == 0) {
        lua_pushvalue(L, 3);
        lua_pushcclosure(L, l_index_wrap, 1);
    } else lua_pushvalue(L, 3);
    lua_setfield(L, -3, name);
    if (!std::strcmp(name, "__index")) {
        const std::uint64_t player = game::local_player();
        std::string spoof;
        const TValue* tv = s2v(L->ci->func.p + 3);
        const Proto* proto = nullptr;
        if (ttisLclosure(tv)) proto = clLvalue(tv)->p;
        else if (ttisCclosure(tv)) {
            const CClosure* c = clCvalue(tv);
            for (int i = 0; i < c->nupvalues; ++i) {
                if (!ttisLclosure(&c->upvalue[i])) continue;
                proto = clLvalue(&c->upvalue[i])->p;
                break;
            }
        }
        if (proto && proto->code) {
            for (int i = 0; i < proto->sizecode; ++i) {
                const Instruction ins = proto->code[i];
                const OpCode op = GET_OPCODE(ins);
                int reg = -1;
                if (op == OP_RETURN1) reg = GETARG_A(ins);
                else if (op == OP_RETURN && GETARG_B(ins) == 2) reg = GETARG_A(ins);
                if (reg < 0) continue;
                for (int j = i - 1; j >= 0 && i - j <= 4; --j) {
                    const Instruction prev = proto->code[j];
                    const OpCode pop = GET_OPCODE(prev);
                    int kx = -1;
                    if (pop == OP_LOADK && GETARG_A(prev) == reg) kx = GETARG_Bx(prev);
                    else if (pop == OP_LOADKX && GETARG_A(prev) == reg && j + 1 < proto->sizecode && GET_OPCODE(proto->code[j + 1]) == OP_EXTRAARG)
                        kx = GETARG_Ax(proto->code[j + 1]);
                    else continue;
                    if (kx < 0 || kx >= proto->sizek || !ttisstring(&proto->k[kx])) break;
                    const TString* ts = tsvalue(&proto->k[kx]);
                    spoof.assign(getstr(ts), tsslen(ts));
                    break;
                }
            }
        }
        if (!player) log(Level::err, "[name] no player");
        else if (spoof.empty()) log(Level::err, "[name] no return string");
        else game::arm_name_hook(player, spoof);
    }
    return 1;
}

int l_getnamecallmethod(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, k_namecall);
    return 1;
}

char g_hooks;

int l_tramp(lua_State* L) {
    int n = lua_gettop(L);
    CClosure* self = clCvalue(s2v(L->ci->func.p));
    lua_rawgetp(L, LUA_REGISTRYINDEX, &g_hooks);
    lua_rawgetp(L, -1, self);
    if (!lua_isfunction(L, -1)) return luaL_error(L, "hookfunction target is gone");
    lua_remove(L, -2);
    lua_insert(L, 1);
    lua_call(L, n, LUA_MULTRET);
    return lua_gettop(L);
}

int l_setreadonly(lua_State* L) {
    luaL_checkany(L, 1);
    lua_pushboolean(L, 1);
    return 1;
}

int l_hookfunction(lua_State* L) {
    if (gc::hookfunction(L)) return 1;
    luaL_checktype(L, 1, LUA_TFUNCTION);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    TValue* dstv = s2v(L->ci->func.p + 1);
    TValue* srcv = s2v(L->ci->func.p + 2);
    lua_checkstack(L, 2);
    if (ttisCclosure(dstv)) {
        if (!ttisCclosure(srcv) && !ttisLclosure(srcv)) return luaL_error(L, "hookfunction expected a function");
        CClosure* dst = clCvalue(dstv);
        if (dst->f == l_tramp) {
            if (lua_rawgetp(L, LUA_REGISTRYINDEX, &g_hooks) != LUA_TTABLE) return luaL_error(L, "hookfunction target is gone");
            lua_rawgetp(L, -1, dst);
            if (!lua_isfunction(L, -1)) return luaL_error(L, "hookfunction target is gone");
            lua_pushvalue(L, 2);
            lua_rawsetp(L, -3, dst);
            return 1;
        }
        CClosure* saved = luaF_newCclosure(L, dst->nupvalues);
        saved->f = dst->f;
        for (int i = 0; i < dst->nupvalues; ++i) setobj(L, &saved->upvalue[i], &dst->upvalue[i]);
        setclCvalue(L, s2v(L->top.p), saved);
        L->top.p++;
        if (lua_rawgetp(L, LUA_REGISTRYINDEX, &g_hooks) != LUA_TTABLE) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_pushvalue(L, -1);
            lua_rawsetp(L, LUA_REGISTRYINDEX, &g_hooks);
        }
        lua_pushvalue(L, 2);
        lua_rawsetp(L, -2, dst);
        lua_pop(L, 1);
        dst->f = l_tramp;
        return 1;
    }
    if (!ttisLclosure(dstv) || !ttisLclosure(srcv)) return luaL_error(L, "hookfunction closures do not match");
    LClosure* dst = clLvalue(dstv);
    LClosure* src = clLvalue(srcv);
    if (src->nupvalues > dst->nupvalues) return luaL_error(L, "hookfunction hook has more upvalues than the target");
    LClosure* saved = luaF_newLclosure(L, dst->nupvalues);
    setclLvalue(L, s2v(L->top.p), saved);
    L->top.p++;
    saved->p = dst->p;
    for (int i = 0; i < dst->nupvalues; ++i) saved->upvals[i] = dst->upvals[i];
    dst->p = src->p;
    for (int i = 0; i < src->nupvalues; ++i) dst->upvals[i] = src->upvals[i];
    return 1;
}

int l_getinstances(lua_State* L) {
    const std::uint64_t dm = datamodel();
    lua_newtable(L);
    if (!dm) return 1;
    std::vector<std::uint64_t> st;
    std::vector<std::uint64_t> kids;
    if (::cheat::luavm::game::children(dm, kids)) st.insert(st.end(), kids.begin(), kids.end());
    int i = 1;
    while (!st.empty()) {
        std::uint64_t cur = st.back();
        st.pop_back();
        ::cheat::luavm::game::push_instance(L, cur);
        lua_rawseti(L, -2, i++);
        kids.clear();
        if (::cheat::luavm::game::children(cur, kids)) st.insert(st.end(), kids.begin(), kids.end());
    }
    return 1;
}

// a light C function is a plain value, only a closure can be hooked in place
void box_cfuncs(lua_State* L, int t) {
    t = lua_absindex(L, t);
    lua_pushnil(L);
    while (lua_next(L, t) != 0) {
        if (ttislcf(s2v(L->top.p - 1))) {
            lua_CFunction f = lua_tocfunction(L, -1);
            lua_pushvalue(L, -2);
            lua_pushnil(L);
            lua_pushcclosure(L, f, 1);
            lua_rawset(L, t);
        }
        lua_pop(L, 1);
    }
}

void lib(lua_State* L, const char* name, luaL_Reg* regs) {
    lua_getglobal(L, name);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, name);
    }
    luaL_setfuncs(L, regs, 0);
    lua_pop(L, 1);
}
} // namespace

void open(lua_State* L) {
    luaL_Reg bit32[] = {
        { "band", l_band }, { "bor", l_bor }, { "bxor", l_bxor }, { "bnot", l_bnot }, { "btest", l_btest },
        { "lshift", l_lshift }, { "rshift", l_rshift }, { "arshift", l_arshift },
        { "extract", l_extract }, { "replace", l_replace },
        { "countlz", l_countlz }, { "countrz", l_countrz }, { "byteswap", l_byteswap },
        { nullptr, nullptr },
    };
    lib(L, "bit32", bit32);
    luaL_Reg str[] = { { "split", l_split }, { nullptr, nullptr } };
    lib(L, "string", str);
    luaL_Reg tab[] = { { "find", l_find }, { "create", l_create }, { "clear", l_clear }, { nullptr, nullptr } };
    lib(L, "table", tab);
    luaL_Reg mathf[] = { { "clamp", l_clamp }, { "round", l_round }, { "sign", l_sign }, { nullptr, nullptr } };
    lib(L, "math", mathf);
    lua_pushcfunction(L, l_getgenv);
    lua_setglobal(L, "getgenv");
    lua_pushcfunction(L, l_getrenv);
    lua_setglobal(L, "getrenv");
    lua_pushcfunction(L, l_getfenv);
    lua_setglobal(L, "getfenv");
    lua_pushcfunction(L, l_setfenv);
    lua_setglobal(L, "setfenv");
    lua_pushcfunction(L, l_checkcaller);
    lua_setglobal(L, "checkcaller");
    lua_pushcfunction(L, l_newcclosure);
    lua_setglobal(L, "newcclosure");
    lua_pushcfunction(L, l_getrawmetatable);
    lua_setglobal(L, "getrawmetatable");
    lua_pushcfunction(L, l_setreadonly);
    lua_setglobal(L, "setreadonly");
    lua_pushcfunction(L, [](lua_State* L) -> int {
        if (!gc::unhook(L)) return luaL_error(L, "unhook expects a gc function");
        return 1;
    });
    lua_setglobal(L, "unhook");
    lua_pushcfunction(L, l_hookmetamethod);
    lua_setglobal(L, "hookmetamethod");
    lua_pushcfunction(L, l_getnamecallmethod);
    lua_setglobal(L, "getnamecallmethod");
    lua_pushcfunction(L, l_hookfunction);
    lua_setglobal(L, "hookfunction");
    lua_pushcfunction(L, l_getinstances);
    lua_setglobal(L, "getinstances");
    lua_pushglobaltable(L);
    box_cfuncs(L, -1);
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_istable(L, -1)) box_cfuncs(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    g_genv.kind = 4;
}
} // namespace cheat::luavm::compat
