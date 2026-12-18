#include "typed_call.h"
#include "../cframe/cframe.h"
#include "../enum-desc/enum_desc.h"
#include "../instance.h"
#include "../vector.h"
#include "../../core/link.h"
#include "../../gate/call_gate.h"
#include "../../reflect/reflect.h"
#include "../../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::luavm::game::typed {
namespace {
enum class Kind { none, empty, boolean, i32, f32, f64, vec3, cframe, shared };

struct Arg {
    Kind kind = Kind::none;
};

struct Sig {
    Kind ret = Kind::empty;
    std::vector<Arg> args;
};

struct Hold {
    lua_State* L = nullptr;
    std::uint64_t ctrl = 0;
};

struct Packed {
    Kind kind = Kind::none;
    std::uint64_t bits = 0;
    std::uint64_t ctrl = 0;
    float raw[12]{};
};

std::mutex g_mu;
std::vector<Hold> g_hold;

bool starts(const std::string& s, std::size_t i, const char* p) { return s.compare(i, std::strlen(p), p) == 0; }

bool skip_enum(const std::string& s, std::size_t& i) {
    while (i + 1 < s.size()) {
        if (s[i] == '@' && s[i + 1] == '@') {
            i += 2;
            return true;
        }
        ++i;
    }
    return false;
}

bool skip_std(const std::string& s, std::size_t& i) {
    const std::size_t e = s.find("@@@std@@", i);
    if (e == std::string::npos) return false;
    i = e + 8;
    return true;
}

bool one(const std::string& s, std::size_t& i, Kind& kind) {
    if (i >= s.size()) return false;
    if (starts(s, i, "_N")) { i += 2; kind = Kind::boolean; return true; }
    if (starts(s, i, "_J")) { i += 2; kind = Kind::i32; return true; }
    if (starts(s, i, "V?$shared_ptr@") || starts(s, i, "?AV?$shared_ptr@") || starts(s, i, "AEBV?$shared_ptr@")) {
        kind = Kind::shared;
        return skip_std(s, i);
    }
    if (starts(s, i, "AEBVCoordinateFrame@2@")) { i += 20; kind = Kind::cframe; return true; }
    if (starts(s, i, "VCoordinateFrame@2@")) { i += 18; kind = Kind::cframe; return true; }
    if (starts(s, i, "?AVCoordinateFrame@")) { kind = Kind::cframe; return skip_enum(s, i); }
    if (starts(s, i, "VVector3@2@")) { i += 10; kind = Kind::vec3; return true; }
    if (s[i] == 'W') { kind = Kind::i32; return skip_enum(s, i); }
    const char c = s[i];
    if (c == 'X') { ++i; kind = Kind::empty; return true; }
    if (c == 'M') { ++i; kind = Kind::f32; return true; }
    if (c == 'N') { ++i; kind = Kind::f64; return true; }
    if (c == 'H' || c == 'I' || c == 'J') { ++i; kind = Kind::i32; return true; }
    return false;
}

bool parse(const std::string& type, Sig& sig) {
    const std::size_t at = type.find("$$A6A");
    if (at == std::string::npos) return false;
    std::size_t i = at + 5;
    if (!one(type, i, sig.ret)) return false;
    if (sig.ret != Kind::empty && sig.ret != Kind::shared && sig.ret != Kind::cframe) return false;
    while (i < type.size() && type[i] != 'Z') {
        if (type[i] == '@' && i + 1 < type.size() && type[i + 1] == 'Z') break;
        if (type[i] == 'X' && (type[i + 1] == 'Z' || (type[i + 1] == '@' && i + 2 < type.size() && type[i + 2] == 'Z'))) break;
        Kind kind = Kind::none;
        if (!one(type, i, kind) || kind == Kind::empty) return false;
        sig.args.push_back({ kind });
        if (sig.args.size() > 4) return false;
    }
    return true;
}

void keep(lua_State* L, std::uint64_t ctrl) {
    if (!ctrl) return;
    std::lock_guard<std::mutex> lock(g_mu);
    g_hold.push_back({ L, ctrl });
}

void drop(std::uint64_t ctrl) {
    if (!ctrl) return;
    std::uint64_t ret = 0;
    gate::call(module() + Offsets::Alloc::SharedRelease, ctrl, 0, 0, 0, &ret);
}

int call_method(lua_State* L) {
    const char* name = lua_tostring(L, lua_upvalueindex(1));
    const auto fn = (std::uintptr_t)lua_touserdata(L, lua_upvalueindex(2));
    const auto self = (std::uintptr_t)lua_touserdata(L, lua_upvalueindex(3));
    std::size_t tlen = 0;
    const char* raw = lua_tolstring(L, lua_upvalueindex(4), &tlen);
    Sig sig;
    if (!raw || !parse(std::string(raw, tlen), sig)) return luaL_error(L, "%s: bad signature", name);
    std::vector<Packed> packed;
    int lua_i = 2;
    for (const Arg& arg : sig.args) {
        Packed p;
        p.kind = arg.kind;
        if (arg.kind == Kind::f32 || arg.kind == Kind::f64) {
            const double n = luaL_checknumber(L, lua_i++);
            if (arg.kind == Kind::f32) {
                const float f = (float)n;
                std::memcpy(&p.bits, &f, 4);
            } else std::memcpy(&p.bits, &n, 8);
        } else if (arg.kind == Kind::boolean) {
            p.bits = lua_toboolean(L, lua_i++) ? 1 : 0;
        } else if (arg.kind == Kind::i32) {
            int n = 0;
            if (!enum_desc::read_value(L, lua_i, n)) n = (int)luaL_checkinteger(L, lua_i);
            ++lua_i;
            p.bits = (std::uint32_t)n;
        } else if (arg.kind == Kind::vec3) {
            float v[3]{};
            if (!read_vector(L, lua_i++, v)) return luaL_error(L, "%s expects a Vector3", name);
            std::memcpy(p.raw, v, sizeof(v));
        } else if (arg.kind == Kind::cframe) {
            float m[12]{};
            if (!read_cframe(L, lua_i++, m)) return luaL_error(L, "%s expects a CFrame", name);
            std::memcpy(p.raw, m, sizeof(m));
        } else if (arg.kind == Kind::shared) {
            if (!lua_isnoneornil(L, lua_i) && !read_instance(L, lua_i, p.bits)) return luaL_error(L, "%s expects an Instance", name);
            ++lua_i;
            if (p.bits) io().read(p.bits + Offsets::Instance::Ctrl, p.ctrl);
        } else return luaL_error(L, "%s: unsupported argument", name);
        packed.push_back(p);
    }
    if (!gate::ready()) return luaL_error(L, "%s: gate %s", name, gate::status());
    std::uint64_t gpr[4] = { self, 0, 0, 0 };
    int slot = 1;
    std::uint64_t stack = 0;
    bool have_stack = false;
    std::uint64_t xmm = 0;
    bool use_xmm = false;
    auto put = [&](std::uint64_t v) {
        if (slot < 4) gpr[slot] = v;
        else if (!have_stack) { stack = v; have_stack = true; }
        else return false;
        ++slot;
        return true;
    };
    std::uint64_t made[2]{};
    bool got = false;
    float cf[12]{};
    {
        std::unique_lock<std::mutex> lock(gate::scratch_lock());
        const char* err = nullptr;
        const std::uintptr_t base = gate::scratch() + 0x200;
        const std::uint8_t zero[0x200]{};
        if (!base || !io().write_bytes(base, zero, sizeof(zero))) err = "scratch";
        const std::uintptr_t retbuf = base;
        if (!err && (sig.ret == Kind::shared || sig.ret == Kind::cframe) && !put(retbuf)) err = "too many arguments";
        std::uintptr_t cursor = base + 0x40;
        for (Packed& p : packed) {
            if (err) break;
            if (p.kind == Kind::f32 || p.kind == Kind::f64) {
                if (use_xmm) { err = "too many floats"; break; }
                xmm = p.bits;
                use_xmm = true;
                ++slot;
                continue;
            }
            if (p.kind == Kind::boolean || p.kind == Kind::i32) {
                if (!put(p.bits)) err = "too many arguments";
                continue;
            }
            if (p.kind == Kind::vec3) {
                io().write_bytes(cursor, p.raw, 12);
                if (!put(cursor)) err = "too many arguments";
                cursor += 0x10;
                continue;
            }
            if (p.kind == Kind::cframe) {
                io().write_bytes(cursor, p.raw, 48);
                if (!put(cursor)) err = "too many arguments";
                cursor += 0x40;
                continue;
            }
            if (p.ctrl) {
                std::uint64_t ret = 0;
                if (!gate::call(module() + Offsets::Alloc::SharedAddRef, p.ctrl, 0, 0, 0, &ret)) err = "addref";
            }
            if (err) break;
            const std::uint64_t sp[2] = { p.bits, p.ctrl };
            io().write_bytes(cursor, sp, sizeof(sp));
            if (!put(cursor)) err = "too many arguments";
            cursor += 0x10;
        }
        std::uint64_t ret = 0;
        if (!err && !gate::call(fn, gpr[0], gpr[1], gpr[2], gpr[3], &ret, stack, nullptr, use_xmm ? &xmm : nullptr)) err = gate::status();
        if (err) {
            lock.unlock();
            return luaL_error(L, "%s failed: %s", name, err);
        }
        if (sig.ret == Kind::shared) {
            io().read_bytes(retbuf, made, sizeof(made));
            got = true;
        } else if (sig.ret == Kind::cframe) {
            io().read_bytes(retbuf, cf, sizeof(cf));
            got = true;
        }
    }
    if (sig.ret == Kind::shared) {
        keep(L, made[1]);
        push_instance(L, got && plausible((std::uintptr_t)made[0]) ? made[0] : 0);
        return 1;
    }
    if (sig.ret == Kind::cframe) {
        push_cframe(L, cf);
        return 1;
    }
    return 0;
}
} // namespace

bool index(lua_State* L, std::uint64_t inst, const char* key) {
    std::uintptr_t fn = 0;
    std::uintptr_t self = 0;
    std::string type;
    if (!reflect::method(inst, key, fn, self, type)) return false;
    Sig sig;
    if (!parse(type, sig)) return false;
    lua_pushstring(L, key);
    lua_pushlightuserdata(L, (void*)fn);
    lua_pushlightuserdata(L, (void*)self);
    lua_pushlstring(L, type.data(), type.size());
    lua_pushcclosure(L, call_method, 4);
    return true;
}

void release(lua_State* L) {
    std::vector<std::uint64_t> ctrls;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        std::vector<Hold> left;
        for (const Hold& h : g_hold) {
            if (h.L == L) ctrls.push_back(h.ctrl);
            else left.push_back(h);
        }
        g_hold.swap(left);
    }
    for (std::uint64_t ctrl : ctrls) drop(ctrl);
}

void shutdown() {
    std::vector<std::uint64_t> ctrls;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (const Hold& h : g_hold) ctrls.push_back(h.ctrl);
        g_hold.clear();
    }
    for (std::uint64_t ctrl : ctrls) drop(ctrl);
}
} // namespace cheat::luavm::game::typed
