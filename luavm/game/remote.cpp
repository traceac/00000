#include "remote.h"
#include "instance.h"
#include "vector.h"
#include "fire-touch/fire_touch.h"
#include "../core/link.h"
#include "../gate/call_gate.h"
#include "../reflect/reflect.h"
#include "../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::luavm::game::remote {
namespace {
enum class Arg { boolean, number, text, inst, vec };

struct Item {
    Arg kind;
    double num = 0;
    std::string text;
    std::uint64_t inst = 0;
    float vec[3]{};
};

int l_void(lua_State* L) {
    std::uint64_t inst = 0;
    if (!read_instance(L, 1, inst)) return luaL_error(L, "call methods with ':'");
    const char* name = lua_tostring(L, lua_upvalueindex(1));
    std::uintptr_t fn = 0;
    std::uintptr_t self = 0;
    std::string type;
    if (!reflect::method(inst, name, fn, self, type)) return luaL_error(L, "%s is not available", name);
    if (!gate::ready()) return luaL_error(L, "%s: gate %s", name, gate::status());
    std::uint64_t ret = 0;
    if (!gate::call(fn, self, 0, 0, 0, &ret)) return luaL_error(L, "%s failed: %s", name, gate::status());
    return 0;
}

bool fill(const Item& it, std::uintptr_t src, std::uintptr_t dst) {
    std::uintptr_t type = module();
    std::uintptr_t mgr = module();
    std::uint8_t obj[0x60]{};
    switch (it.kind) {
    case Arg::boolean:
        type += Offsets::Variant::TypeBool;
        mgr += Offsets::Variant::MgrBool;
        obj[0] = it.num != 0;
        break;
    case Arg::number:
        type += Offsets::Variant::TypeDouble;
        mgr += Offsets::Variant::MgrDouble;
        std::memcpy(obj, &it.num, 8);
        break;
    case Arg::vec:
        type += Offsets::Variant::TypeVector3;
        mgr += Offsets::Variant::MgrVector3;
        std::memcpy(obj, it.vec, 12);
        break;
    case Arg::inst: {
        type += Offsets::Variant::TypeInstance;
        mgr += Offsets::Variant::MgrInstance;
        std::uint64_t ctrl = 0;
        io().read(it.inst + Offsets::Instance::Ctrl, ctrl);
        std::memcpy(obj, &it.inst, 8);
        std::memcpy(obj + 8, &ctrl, 8);
        break;
    }
    case Arg::text: {
        type += Offsets::Variant::TypeString;
        mgr += Offsets::Variant::MgrString;
        const std::uint64_t len = it.text.size();
        std::uint64_t cap = 15;
        if (len < 16) {
            std::memcpy(obj, it.text.data(), it.text.size());
        } else {
            const std::uint64_t ptr = src + 0x40;
            std::memcpy(obj, &ptr, 8);
            cap = len;
            io().write_bytes(src + 0x40, it.text.c_str(), it.text.size() + 1);
        }
        std::memcpy(obj + 0x10, &len, 8);
        std::memcpy(obj + 0x18, &cap, 8);
        break;
    }
    }
    std::uintptr_t copy = 0;
    std::uintptr_t table = mgr;
    if (!io().read(table, copy) || copy < module() || copy >= module() + module_size()) return false;
    const std::uint64_t head[2] = { type, mgr };
    const std::uint8_t zero[Offsets::Variant::Size - Offsets::Variant::Storage]{};
    std::uint64_t ret = 0;
    return io().write_bytes(dst, head, sizeof(head)) && io().write_bytes(dst + Offsets::Variant::Storage, zero, sizeof(zero)) &&
        io().write_bytes(src, obj, it.kind == Arg::text && it.text.size() >= 16 ? 0x20 : sizeof(obj)) &&
        gate::call(copy, src, dst + Offsets::Variant::Storage, 0, 0, &ret);
}

int l_fire(lua_State* L) {
    std::uint64_t inst = 0;
    if (!read_instance(L, 1, inst)) return luaL_error(L, "call methods with ':'");
    const char* name = lua_tostring(L, lua_upvalueindex(1));
    std::uintptr_t fn = 0;
    std::uintptr_t self = 0;
    std::string type;
    if (!reflect::method(inst, name, fn, self, type)) return luaL_error(L, "%s is not available", name);
    std::vector<Item> items;
    for (int i = 2; i <= lua_gettop(L); ++i) {
        Item it{};
        std::uint64_t other = 0;
        const int t = lua_type(L, i);
        if (t == LUA_TBOOLEAN) {
            it.kind = Arg::boolean;
            it.num = lua_toboolean(L, i);
        } else if (t == LUA_TNUMBER) {
            it.kind = Arg::number;
            it.num = lua_tonumber(L, i);
        } else if (t == LUA_TSTRING) {
            std::size_t len = 0;
            const char* s = lua_tolstring(L, i, &len);
            if (len > 0x800) return luaL_error(L, "%s: argument #%d is too long", name, i - 1);
            it.kind = Arg::text;
            it.text.assign(s, len);
        } else if (read_instance(L, i, other)) {
            it.kind = Arg::inst;
            it.inst = other;
        } else if (read_vector(L, i, it.vec)) {
            it.kind = Arg::vec;
        } else {
            return luaL_error(L, "%s: unsupported argument #%d (%s)", name, i - 1, luaL_typename(L, i));
        }
        items.push_back(std::move(it));
    }
    if (!gate::ready()) return luaL_error(L, "%s: gate %s", name, gate::status());
    const std::size_t n = items.size();
    const std::uintptr_t buf = gate::arena(n * Offsets::Variant::Size + 0x30);
    if (!buf) return luaL_error(L, "%s: out of memory", name);
    const std::uintptr_t ctrl = buf + n * Offsets::Variant::Size;
    bool ok = true;
    {
        std::lock_guard<std::mutex> lock(gate::scratch_lock());
        const std::uintptr_t src = gate::scratch() + 0x500;
        for (std::size_t i = 0; ok && i < n; ++i) ok = fill(items[i], src, buf + i * Offsets::Variant::Size);
        if (ok) {
            std::uint8_t block[0x30]{};
            const std::uint64_t vtable = module() + Offsets::Reflection::TupleCtrlVtable;
            const std::uint32_t counts[2] = { 2, 1 };
            const std::uint64_t vec[3] = { buf, buf + n * Offsets::Variant::Size, buf + n * Offsets::Variant::Size };
            std::memcpy(block, &vtable, 8);
            std::memcpy(block + 8, counts, 8);
            std::memcpy(block + 0x10, vec, sizeof(vec));
            const std::uint64_t sp[2] = { ctrl + 0x10, ctrl };
            std::uint64_t ret = 0;
            ok = io().write_bytes(ctrl, block, sizeof(block)) && io().write_bytes(src + 0x100, sp, sizeof(sp)) && gate::call(fn, self, src + 0x100, 0, 0, &ret);
        }
    }
    if (!ok) return luaL_error(L, "%s failed: %s", name, gate::status());
    return 0;
}

int l_fireclick(lua_State* L) {
    std::uint64_t cd = 0;
    std::uint64_t player = 0;
    if (!read_instance(L, 1, cd) || !read_instance(L, 2, player) || !player) return luaL_error(L, "fireclickdetector expects a ClickDetector");
    const std::uint64_t action = (std::uint64_t)luaL_optinteger(L, 3, 0);
    std::uint64_t ctrl = 0;
    io().read(player + Offsets::Instance::Ctrl, ctrl);
    if (!gate::ready()) return luaL_error(L, "fireclickdetector: gate %s", gate::status());
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t sp = gate::scratch() + 0x500;
    const std::uint64_t pair[2] = { player, ctrl };
    std::uint64_t ret = 0;
    if (ctrl && !gate::call(module() + Offsets::Alloc::SharedAddRef, ctrl, 0, 0, 0, &ret))
        return luaL_error(L, "fireclickdetector failed: %s", gate::status());
    if (!io().write_bytes(sp, pair, sizeof(pair)) || !gate::call(module() + Offsets::ClickDetector::ClickSend, 0, cd, sp, action, &ret))
        return luaL_error(L, "fireclickdetector failed: %s", gate::status());
    return 0;
}

} // namespace

void open(lua_State* L) {
    lua_pushcfunction(L, l_fireclick);
    lua_setglobal(L, "__fireclick");
    lua_pushcfunction(L, fire_touch);
    lua_pushvalue(L, -1);
    lua_setglobal(L, "firetouchinterest");
    lua_setglobal(L, "firetouch");
    luaL_dostring(L,
        "local ev = { MouseClick = 0, MouseHoverEnter = 1, MouseHoverLeave = 2, RightMouseClick = 3 } "
        "function fireclickdetector(cd, a, b) __fireclick(cd, game:GetService('Players').LocalPlayer, ev[a] or ev[b] or 0) end");
}

bool index(lua_State* L, std::uint64_t inst, const char* key) {
    std::uintptr_t fn = 0;
    std::uintptr_t self = 0;
    std::string type;
    if (!reflect::method(inst, key, fn, self, type)) return false;
    const bool tuple = type.find("Tuple") != std::string::npos || std::strcmp(key, "FireServer") == 0;
    const bool none = !tuple && (type.find("EAAXXZ") != std::string::npos || type.find("EBAXXZ") != std::string::npos || type.find("A6AXXZ") != std::string::npos);
    if (!tuple && !none) return false;
    lua_pushstring(L, key);
    lua_pushcclosure(L, tuple ? l_fire : l_void, 1);
    return true;
}
} // namespace cheat::luavm::game::remote
