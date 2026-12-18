#include "variant.h"
#include "../cframe/cframe.h"
#include "../instance.h"
#include "../vector.h"
#include "../types.h"
#include "../../core/link.h"
#include "../../../offsets/offsets.h"

extern "C" {
#include "lua.h"
}

#include <cstring>
#include <mutex>
#include <unordered_map>

namespace cheat::luavm::game::variant {
namespace {
std::mutex g_mu;
std::unordered_map<std::uintptr_t, std::string> g_label;

std::uint64_t q(const std::uint8_t* p) {
    std::uint64_t v = 0;
    std::memcpy(&v, p, 8);
    return v;
}

bool same(std::uintptr_t mgr, std::uintptr_t rva) { return mgr == module() + rva; }

bool plain(std::uintptr_t mgr) {
    return same(mgr, Offsets::Variant::MgrBool) || same(mgr, Offsets::Variant::MgrDouble) || same(mgr, Offsets::Variant::MgrFloat) ||
        same(mgr, Offsets::Variant::MgrInt) || same(mgr, Offsets::Variant::MgrVector3) || same(mgr, Offsets::Variant::MgrVector2) ||
        same(mgr, Offsets::Variant::MgrColor3) || same(mgr, Offsets::Variant::MgrUDim2) || same(mgr, Offsets::Variant::MgrCFrame);
}

bool remote_string(const std::uint8_t* st, std::string& out) {
    std::uint64_t len = 0;
    std::uint64_t cap = 0;
    std::memcpy(&len, st + 0x10, 8);
    std::memcpy(&cap, st + 0x18, 8);
    if (len > 0x10000) return false;
    if (!len) {
        out.clear();
        return true;
    }
    out.resize((std::size_t)len);
    if (cap < 16) {
        std::memcpy(out.data(), st, out.size());
        return true;
    }
    const std::uintptr_t chars = (std::uintptr_t)q(st);
    return plausible(chars) && io().read_bytes(chars, out.data(), out.size());
}

std::string type_label(std::uintptr_t type) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_label.find(type);
    if (it != g_label.end()) return it->second;
    std::string label = "Variant";
    std::uintptr_t vt = 0;
    if (plausible(type) && io().read(type, vt) && plausible(vt)) {
        std::uintptr_t col = 0;
        std::uint32_t td = 0;
        char text[240]{};
        if (io().read(vt - 8, col) && plausible(col) && io().read(col + 0xC, td) && io().read_bytes(module() + td + 0x10, text, sizeof(text) - 1)) label = text;
    }
    g_label.emplace(type, label);
    return label;
}

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

void decode_unknown(const std::uint8_t* local, Value& out) {
    const std::uint8_t* st = local + 0x10;
    const std::string label = type_label((std::uintptr_t)q(local));
    if (has(label, "shared_ptr@V") && has(label, "@RBX@@@std@@")) {
        const std::uint64_t inst = q(st);
        out.kind = plausible((std::uintptr_t)inst) ? Value::Kind::instance : Value::Kind::nil;
        out.inst = inst;
        return;
    }
    if (has(label, "PropertyDescriptor")) {
        std::uintptr_t name = 0;
        const std::uintptr_t desc = (std::uintptr_t)q(st);
        if (plausible(desc) && io().read(desc + 8, name) && plausible(name) && read_string(name, out.text)) out.kind = Value::Kind::text;
        return;
    }
    if (has(label, "@W4")) {
        std::int32_t n = 0;
        std::memcpy(&n, st, 4);
        out.kind = Value::Kind::number;
        out.number = n;
        return;
    }
    out.kind = Value::Kind::text;
    out.text = label;
    const std::size_t at = out.text.rfind("@@");
    if (at != std::string::npos) out.text.resize(at);
}
} // namespace

bool decode(const std::uint8_t* local, Value& out) {
    out = Value();
    const std::uintptr_t mgr = (std::uintptr_t)q(local + 8);
    const std::uint8_t* st = local + 0x10;
    if (same(mgr, Offsets::Variant::MgrBool)) {
        out.kind = Value::Kind::boolean;
        out.flag = st[0] != 0;
    } else if (same(mgr, Offsets::Variant::MgrDouble)) {
        out.kind = Value::Kind::number;
        std::memcpy(&out.number, st, 8);
    } else if (same(mgr, Offsets::Variant::MgrFloat)) {
        float f = 0;
        std::memcpy(&f, st, 4);
        out.kind = Value::Kind::number;
        out.number = f;
    } else if (same(mgr, Offsets::Variant::MgrInt)) {
        std::int32_t n = 0;
        std::memcpy(&n, st, 4);
        out.kind = Value::Kind::number;
        out.number = n;
    } else if (same(mgr, Offsets::Variant::MgrString)) {
        out.kind = remote_string(st, out.text) ? Value::Kind::text : Value::Kind::nil;
    } else if (same(mgr, Offsets::Variant::MgrInstance)) {
        out.inst = q(st);
        out.kind = plausible((std::uintptr_t)out.inst) ? Value::Kind::instance : Value::Kind::nil;
    } else if (same(mgr, Offsets::Variant::MgrVector3)) {
        out.kind = Value::Kind::vector3;
        std::memcpy(out.f, st, 12);
    } else if (same(mgr, Offsets::Variant::MgrVector2)) {
        out.kind = Value::Kind::vector2;
        std::memcpy(out.f, st, 8);
    } else if (same(mgr, Offsets::Variant::MgrColor3)) {
        out.kind = Value::Kind::color3;
        std::memcpy(out.f, st, 12);
    } else if (same(mgr, Offsets::Variant::MgrUDim2)) {
        out.kind = Value::Kind::udim2;
        std::memcpy(&out.f[0], st, 4);
        std::memcpy(&out.offset[0], st + 4, 4);
        std::memcpy(&out.f[1], st + 8, 4);
        std::memcpy(&out.offset[1], st + 12, 4);
    } else if (same(mgr, Offsets::Variant::MgrCFrame)) {
        out.kind = Value::Kind::cframe;
        std::memcpy(out.f, st, 48);
    } else if (!mgr) {
        out.kind = Value::Kind::nil;
    } else {
        decode_unknown(local, out);
    }
    return true;
}

void push(lua_State* L, const Value& v) {
    switch (v.kind) {
    case Value::Kind::nil: lua_pushnil(L); break;
    case Value::Kind::boolean: lua_pushboolean(L, v.flag); break;
    case Value::Kind::number: lua_pushnumber(L, v.number); break;
    case Value::Kind::text: lua_pushlstring(L, v.text.data(), v.text.size()); break;
    case Value::Kind::instance: push_instance(L, v.inst); break;
    case Value::Kind::vector3: push_vector(L, v.f[0], v.f[1], v.f[2]); break;
    case Value::Kind::vector2: push_vec2(L, v.f[0], v.f[1]); break;
    case Value::Kind::color3: push_color(L, v.f[0], v.f[1], v.f[2]); break;
    case Value::Kind::udim2:
        lua_getglobal(L, "UDim2");
        lua_getfield(L, -1, "new");
        lua_remove(L, -2);
        lua_pushnumber(L, v.f[0]);
        lua_pushinteger(L, v.offset[0]);
        lua_pushnumber(L, v.f[1]);
        lua_pushinteger(L, v.offset[1]);
        lua_call(L, 4, 1);
        break;
    case Value::Kind::cframe: {
        float m[12];
        std::memcpy(m, v.f, sizeof(m));
        push_cframe(L, m);
        break;
    }
    }
}

std::uintptr_t destroy_fn(const std::uint8_t* local) {
    const std::uintptr_t mgr = (std::uintptr_t)q(local + 8);
    if (!plausible(mgr) || plain(mgr)) return 0;
    if (same(mgr, Offsets::Variant::MgrString)) {
        std::uint64_t cap = 0;
        std::memcpy(&cap, local + 0x10 + 0x18, 8);
        if (cap < 16) return 0;
    }
    std::uintptr_t fn = 0;
    if (!io().read(mgr + 0x10, fn)) return 0;
    if (fn < module() || fn >= module() + module_size()) return 0;
    return fn;
}
} // namespace cheat::luavm::game::variant
