#include "props.h"
#include "batch/batch.h"
#include "cframe/cframe.h"
#include "instance.h"
#include "types.h"
#include "vector.h"
#include "../core/link.h"
#include "../gate/call_gate.h"
#include "../reflect/reflect.h"
#include "enum-desc/enum_desc.h"
#include "variant/variant.h"
#include "../gate/call-many/call_many.h"
#include "../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstring>
#include <mutex>
#include <string>

namespace cheat::luavm::game::props {
namespace {
enum class Kind { none, plain, enum_, ref };

bool starts(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

bool code(std::uintptr_t p) { return p >= module() && p < module() + module_size(); }

Kind kind_of(const std::string& type) {
    if (starts(type, ".?AV?$PropDescriptor@")) return Kind::plain;
    if (starts(type, ".?AV?$EnumPropDescriptor@")) return Kind::enum_;
    if (starts(type, ".?AV?$RefPropDescriptor@")) return Kind::ref;
    return Kind::none;
}

std::string value_token(const std::string& type) {
    const std::size_t a = type.find("@RBX@@");
    const std::size_t b = type.rfind("@Reflection@RBX@@");
    if (a == std::string::npos || b == std::string::npos || b < a + 6) return "";
    return type.substr(a + 6, b - (a + 6));
}

struct Value {
    std::uint8_t raw[0x30]{};
    std::size_t size = 0;
    std::string text;
    bool is_text = false;
};

void pack(lua_State* L, int idx, Kind kind, const std::string& tok, const char* name, Value& v) {
    if (kind == Kind::enum_) {
        int n = 0;
        if (!enum_desc::read_value(L, idx, n)) n = (int)luaL_checkinteger(L, idx);
        const std::int32_t bits = n;
        std::memcpy(v.raw, &bits, 4);
        v.size = 4;
    } else if (kind == Kind::ref) {
        std::uint64_t addr = 0;
        if (!lua_isnil(L, idx) && !read_instance(L, idx, addr)) luaL_error(L, "%s expects an Instance or nil", name);
        std::memcpy(v.raw, &addr, 8);
        v.size = 8;
    } else if (tok == "_N") {
        v.raw[0] = lua_toboolean(L, idx) ? 1 : 0;
        v.size = 1;
    } else if (tok == "M") {
        const float f = (float)luaL_checknumber(L, idx);
        std::memcpy(v.raw, &f, 4);
        v.size = 4;
    } else if (tok == "H" || tok == "VBrickColor@2@") {
        const std::int32_t n = (std::int32_t)luaL_checkinteger(L, idx);
        std::memcpy(v.raw, &n, 4);
        v.size = 4;
    } else if (tok == "N") {
        const double d = luaL_checknumber(L, idx);
        std::memcpy(v.raw, &d, 8);
        v.size = 8;
    } else if (tok == "_J") {
        const std::int64_t n = (std::int64_t)luaL_checkinteger(L, idx);
        std::memcpy(v.raw, &n, 8);
        v.size = 8;
    } else if (tok == "VVector3@2@") {
        float f[3];
        if (!read_vector(L, idx, f)) luaL_error(L, "%s expects a Vector3", name);
        std::memcpy(v.raw, f, 12);
        v.size = 12;
    } else if (tok == "VVector2@2@") {
        float f[2];
        if (!read_vec2(L, idx, f)) luaL_error(L, "%s expects a Vector2", name);
        std::memcpy(v.raw, f, 8);
        v.size = 8;
    } else if (tok == "VColor3@2@") {
        float f[3];
        if (!read_color(L, idx, f) && !read_vector(L, idx, f)) luaL_error(L, "%s expects a Color3", name);
        std::memcpy(v.raw, f, 12);
        v.size = 12;
    } else if (tok == "VUDim2@2@") {
        std::uint8_t b[16];
        if (!read_udim2(L, idx, b)) luaL_error(L, "%s expects a UDim2", name);
        std::memcpy(v.raw, b, 16);
        v.size = 16;
    } else if (tok == "VCoordinateFrame@2@") {
        float m[12];
        if (!read_cframe(L, idx, m)) luaL_error(L, "%s expects a CFrame", name);
        std::memcpy(v.raw, m, sizeof(m));
        v.size = sizeof(m);
    } else if (tok.find("basic_string") != std::string::npos) {
        std::size_t len = 0;
        const char* s = luaL_checklstring(L, idx, &len);
        if (len > 0x800) luaL_error(L, "%s: string too long", name);
        v.text.assign(s, len);
        v.is_text = true;
    } else {
        luaL_error(L, "%s: unsupported type %s", name, tok.c_str());
    }
}
} // namespace

bool set(lua_State* L, std::uint64_t inst, const char* name, int idx) {
    reflect::Member m;
    if (!reflect::member(inst, name, m)) return false;
    const Kind kind = kind_of(m.type);
    if (kind == Kind::none) return false;
    const std::uintptr_t acc = reflect::accessor(m);
    if (!acc) return luaL_error(L, "%s: no accessor", name) != 0;
    if (!reflect::writable(acc)) return luaL_error(L, "%s is read only", name) != 0;
    Value v;
    pack(L, idx, kind, value_token(m.type), name, v);
    if (!gate::ready()) return luaL_error(L, "%s: gate %s", name, gate::status()) != 0;
    std::uintptr_t vt = 0;
    std::uintptr_t fn = 0;
    if (!io().read(acc, vt) || !io().read(vt + Offsets::Reflection::AccessorSet, fn) || !code(fn)) return luaL_error(L, "%s: bad accessor", name) != 0;
    if (g_batch.on) {
        gate::Cmd c;
        c.fn = fn;
        c.a0 = acc;
        c.a1 = inst;
        std::memcpy(c.raw, v.raw, sizeof(c.raw));
        c.size = v.size;
        c.text = v.text;
        c.is_text = v.is_text;
        g_batch.cmds.push_back(std::move(c));
        return true;
    }
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(gate::scratch_lock());
        const std::uintptr_t buf = gate::scratch() + 0x400;
        if (v.is_text) {
            std::uint8_t obj[0x20]{};
            const std::uint64_t len = v.text.size();
            std::uint64_t cap = 15;
            if (len < 16) {
                std::memcpy(obj, v.text.data(), v.text.size());
            } else {
                const std::uint64_t ptr = buf + 0x40;
                std::memcpy(obj, &ptr, 8);
                cap = len;
                io().write_bytes(buf + 0x40, v.text.c_str(), v.text.size() + 1);
            }
            std::memcpy(obj + 0x10, &len, 8);
            std::memcpy(obj + 0x18, &cap, 8);
            io().write_bytes(buf, obj, sizeof(obj));
        } else {
            io().write_bytes(buf, v.raw, v.size);
        }
        std::uint64_t ret = 0;
        ok = gate::call(fn, acc, inst, buf, 0, &ret);
    }
    if (!ok) return luaL_error(L, "%s failed: %s", name, gate::status()) != 0;
    return true;
}

bool get(lua_State* L, std::uint64_t inst, const char* name) {
    reflect::Member m;
    if (!reflect::member(inst, name, m)) return false;
    const Kind kind = kind_of(m.type);
    const std::string tok = value_token(m.type);
    const bool scalar = kind == Kind::enum_ || kind == Kind::ref || tok == "_N" || tok == "M" || tok == "H" || tok == "N" || tok == "_J" || tok == "VBrickColor@2@";
    if (kind == Kind::none) return false;
    if (!scalar) {
        std::uintptr_t mgr = 0;
        int nbytes = 0;
        if (tok == "VVector3@2@") { mgr = Offsets::Variant::MgrVector3; nbytes = 12; }
        else if (tok == "VVector2@2@") { mgr = Offsets::Variant::MgrVector2; nbytes = 8; }
        else if (tok == "VColor3@2@") { mgr = Offsets::Variant::MgrColor3; nbytes = 12; }
        else if (tok == "VUDim2@2@") { mgr = Offsets::Variant::MgrUDim2; nbytes = 16; }
        else if (tok == "VCoordinateFrame@2@") { mgr = Offsets::Variant::MgrCFrame; nbytes = 48; }
        else if (tok.find("basic_string") != std::string::npos) { mgr = Offsets::Variant::MgrString; nbytes = 0x20; }
        else return false;
        const std::uintptr_t acc = reflect::accessor(m);
        std::uintptr_t vt = 0;
        std::uintptr_t fn = 0;
        if (!acc || !io().read(acc, vt) || !io().read(vt + Offsets::Reflection::AccessorGet, fn) || !code(fn)) return false;
        if (!gate::ready()) return luaL_error(L, "%s: gate %s", name, gate::status()) != 0;
        std::uint8_t local[Offsets::Variant::Size]{};
        const std::uint64_t manager = module() + mgr;
        std::memcpy(local + 8, &manager, 8);
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(gate::scratch_lock());
            const std::uintptr_t out = gate::scratch() + 0x800;
            const std::uint8_t zero[64]{};
            std::uint64_t ret = 0;
            ok = io().write_bytes(out, zero, sizeof(zero)) && gate::call(fn, acc, out, inst, 0, &ret) && io().read_bytes(out, local + Offsets::Variant::Storage, (std::size_t)nbytes);
            if (!ok) return luaL_error(L, "%s failed: %s", name, gate::status()) != 0;
            variant::Value value;
            variant::decode(local, value);
            variant::push(L, value);
            const std::uintptr_t free = variant::destroy_fn(local);
            if (free) {
                gate::Cmd cmd;
                cmd.fn = free;
                cmd.a0 = out;
                gate::call_many({ cmd });
            }
        }
        return true;
    }
    const std::uintptr_t acc = reflect::accessor(m);
    std::uintptr_t vt = 0;
    std::uintptr_t fn = 0;
    if (!acc || !io().read(acc, vt) || !io().read(vt + Offsets::Reflection::AccessorGet, fn) || !code(fn)) return false;
    if (!gate::ready()) return luaL_error(L, "%s: gate %s", name, gate::status()) != 0;
    std::uint64_t ret = 0;
    std::uint64_t fret = 0;
    if (!gate::call(fn, acc, inst, 0, 0, &ret, 0, &fret)) return luaL_error(L, "%s failed: %s", name, gate::status()) != 0;
    if (kind == Kind::ref) {
        push_instance(L, plausible((std::uintptr_t)ret) ? ret : 0);
    } else if (kind == Kind::enum_) {
        std::uintptr_t desc = 0;
        io().read(m.desc + Offsets::Reflection::PropAccessor, desc);
        if (!enum_desc::push_value(L, desc, (std::int32_t)ret)) lua_pushinteger(L, (std::int32_t)ret);
    } else if (tok == "H") {
        lua_pushinteger(L, (std::int32_t)ret);
    } else if (tok == "_N") {
        lua_pushboolean(L, (ret & 0xFF) != 0);
    } else if (tok == "M") {
        float f = 0.f;
        std::memcpy(&f, &fret, 4);
        lua_pushnumber(L, f);
    } else if (tok == "N") {
        double d = 0;
        std::memcpy(&d, &fret, 8);
        lua_pushnumber(L, d);
    } else {
        lua_pushinteger(L, (lua_Integer)ret);
    }
    return true;
}
} // namespace cheat::luavm::game::props
