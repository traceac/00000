#include "instance.h"
#include "object.h"
#include "props.h"
#include "raycast.h"
#include "remote.h"
#include "types.h"
#include "vector.h"
#include "batch/batch.h"
#include "signal/signal.h"
#include "typed-call/typed_call.h"
#include "../net/net.h"
#include "cframe/cframe.h"
#include "enum-material/enum_material.h"
#include "render-step/render_step.h"
#include "wait-for-child/wait_for_child.h"
#include "../core/link.h"
#include "../gate/call_gate.h"
#include "../reflect/reflect.h"
#include "variant/variant.h"
#include "../gate/call-many/call_many.h"
#include "../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::luavm::game {
namespace {
constexpr const char* k_mt = "cheat.Instance";

struct Inst {
    std::uint64_t addr;
};

Inst* check(lua_State* L, int idx) { return static_cast<Inst*>(luaL_checkudata(L, idx, k_mt)); }

void push_inst(lua_State* L, std::uint64_t addr) {
    if (!addr) {
        lua_pushnil(L);
        return;
    }
    Inst* u = static_cast<Inst*>(lua_newuserdatauv(L, sizeof(Inst), 0));
    u->addr = addr;
    luaL_setmetatable(L, k_mt);
}

std::uint64_t find_child(std::uint64_t inst, const char* text, bool by_class, bool deep) {
    std::vector<std::uint64_t> kids;
    if (!children(inst, kids)) return 0;
    for (std::uint64_t kid : kids) {
        std::string s;
        if ((by_class ? read_class(kid, s) : read_name(kid, s)) && s == text) return kid;
    }
    if (!deep) return 0;
    for (std::uint64_t kid : kids)
        if (const std::uint64_t hit = find_child(kid, text, by_class, true)) return hit;
    return 0;
}

bool read_sso(std::uintptr_t field, std::string& out) {
    std::uint64_t len = 0;
    std::uint64_t cap = 0;
    if (!io().read(field + 0x10, len) || !io().read(field + 0x18, cap) || len > 64) return false;
    out.assign((std::size_t)len, '\0');
    if (!len) return true;
    if (cap < 16) return io().read_bytes(field, out.data(), (std::size_t)len);
    std::uintptr_t ptr = 0;
    if (!io().read(field, ptr) || !plausible(ptr)) return false;
    return io().read_bytes(ptr, out.data(), (std::size_t)len);
}

bool read_key(std::uintptr_t ent, std::string& out) {
    std::uintptr_t p = 0;
    if (io().read(ent + Offsets::Attribute::Key, p) && read_sso(p, out) && !out.empty()) return true;
    return read_sso(ent + Offsets::Attribute::Key, out) && !out.empty();
}

bool known_mgr(std::uintptr_t mgr) {
    if (mgr < module() || mgr >= module() + module_size()) return false;
    const std::uintptr_t r = mgr - module();
    return r == Offsets::Variant::MgrBool || r == Offsets::Variant::MgrDouble || r == Offsets::Variant::MgrString ||
        r == Offsets::Variant::MgrInstance || r == Offsets::Variant::MgrFloat || r == Offsets::Variant::MgrInt ||
        r == Offsets::Variant::MgrVector3;
}

bool variant_at(std::uintptr_t at) {
    std::uintptr_t type = 0;
    std::uintptr_t mgr = 0;
    return io().read(at, type) && io().read(at + 8, mgr) && plausible(type) && known_mgr(mgr);
}

bool find_variant(std::uintptr_t node, std::uintptr_t& at) {
    for (std::uintptr_t off = 0x20; off <= 0x80; off += 8) {
        if (!variant_at(node + off)) continue;
        at = node + off;
        return true;
    }
    return false;
}

bool node_key(std::uintptr_t node, std::string& key) {
    for (std::uintptr_t at : { std::uintptr_t(0x20), std::uintptr_t(0x28) }) {
        std::uint64_t len = 0;
        std::uint64_t cap = 0;
        if (!io().read(node + at + 0x10, len) || !io().read(node + at + 0x18, cap) || len == 0 || len > 128) continue;
        key.assign((std::size_t)len, '\0');
        if (cap < 16) {
            if (!io().read_bytes(node + at, key.data(), (std::size_t)len)) continue;
        } else {
            std::uintptr_t ptr = 0;
            if (!io().read(node + at, ptr) || !plausible(ptr) || !io().read_bytes(ptr, key.data(), (std::size_t)len)) continue;
        }
        return true;
    }
    return false;
}

bool map_node(std::uintptr_t node, const char* name, std::uintptr_t& variant) {
    if (!plausible(node)) return false;
    std::uint8_t nilb = 0;
    io().read(node + 0x19, nilb);
    if (nilb) return false;
    std::string key;
    if (!node_key(node, key) || key != name) return false;
    return find_variant(node, variant);
}

bool walk_tree(std::uintptr_t map, const char* name, std::uintptr_t& variant) {
    std::uintptr_t head = 0;
    if (!io().read(map, head) || !plausible(head)) return false;
    std::uintptr_t cur = 0;
    if (!io().read(head + 8, cur) || !plausible(cur)) return false;
    for (int n = 0; n < 64 && plausible(cur); ++n) {
        std::uint8_t nilb = 0;
        io().read(cur + 0x19, nilb);
        if (nilb) break;
        if (map_node(cur, name, variant)) return true;
        std::string key;
        std::uintptr_t next = 0;
        if (node_key(cur, key) && std::string(name) < key)
            io().read(cur, next);
        else
            io().read(cur + 0x10, next);
        if (!plausible(next) || next == cur) break;
        cur = next;
    }
    return false;
}

bool each_attr(std::uint64_t inst, const char* name, std::uintptr_t& variant) {
    std::uintptr_t maps[4]{};
    int n = 0;
    std::uintptr_t stor = 0;
    if (io().read(inst + Offsets::Instance::AttributeContainer, stor) && plausible(stor)) maps[n++] = stor;
    std::uintptr_t cmap = 0;
    if (io().read(inst + Offsets::Instance::ComponentMap, cmap) && plausible(cmap)) {
        std::uintptr_t b = 0;
        std::uintptr_t e = 0;
        io().read(cmap, b);
        io().read(cmap + 8, e);
        if (plausible(b) && e > b && (e - b) < 0x200) {
            for (std::uintptr_t s = b; s + 16 <= e && n < 4; s += 16) {
                std::uintptr_t p = 0;
                if (io().read(s, p) && plausible(p)) maps[n++] = p;
            }
        }
    }
    for (int i = 0; i < n; ++i)
        if (walk_tree(maps[i], name, variant)) return true;
    return false;
}

void collect_attr_nodes(std::uintptr_t node, int depth, std::vector<std::uintptr_t>& out) {
    if (depth > 48 || out.size() > 256 || !plausible(node)) return;
    std::uint8_t nilb = 0;
    io().read(node + 0x19, nilb);
    if (nilb) return;
    for (std::uintptr_t have : out)
        if (have == node) return;
    std::uintptr_t left = 0;
    std::uintptr_t right = 0;
    io().read(node, left);
    io().read(node + 0x10, right);
    out.push_back(node);
    collect_attr_nodes(left, depth + 1, out);
    collect_attr_nodes(right, depth + 1, out);
}

bool pack_attr(lua_State* L, int idx, std::uintptr_t dst, std::uintptr_t src) {
    std::uintptr_t type = module();
    std::uintptr_t mgr = module();
    std::uint8_t raw[0x40]{};
    std::uint64_t other = 0;
    if (lua_type(L, idx) == LUA_TBOOLEAN) {
        type += Offsets::Variant::TypeBool;
        mgr += Offsets::Variant::MgrBool;
        raw[0] = lua_toboolean(L, idx) ? 1 : 0;
    } else if (lua_type(L, idx) == LUA_TNUMBER) {
        type += Offsets::Variant::TypeDouble;
        mgr += Offsets::Variant::MgrDouble;
        const double n = lua_tonumber(L, idx);
        std::memcpy(raw, &n, 8);
    } else if (lua_type(L, idx) == LUA_TSTRING) {
        type += Offsets::Variant::TypeString;
        mgr += Offsets::Variant::MgrString;
        std::size_t len = 0;
        const char* s = lua_tolstring(L, idx, &len);
        if (!s || len > 0x200) return false;
        std::uint64_t cap = 15;
        const std::uint64_t nlen = len;
        if (len < 16) std::memcpy(raw, s, len);
        else {
            const std::uint64_t ptr = src + 0x40;
            std::memcpy(raw, &ptr, 8);
            cap = len;
            if (!io().write_bytes(src + 0x40, s, len + 1)) return false;
        }
        std::memcpy(raw + 0x10, &nlen, 8);
        std::memcpy(raw + 0x18, &cap, 8);
    } else if (read_instance(L, idx, other)) {
        type += Offsets::Variant::TypeInstance;
        mgr += Offsets::Variant::MgrInstance;
        std::uint64_t ctrl = 0;
        io().read(other + Offsets::Instance::Ctrl, ctrl);
        std::memcpy(raw, &other, 8);
        std::memcpy(raw + 8, &ctrl, 8);
    } else return false;
    std::uint8_t old[Offsets::Variant::Size]{};
    io().read_bytes(dst, old, sizeof(old));
    const std::uintptr_t free = variant::destroy_fn(old);
    if (free) {
        gate::Cmd cmd;
        cmd.fn = free;
        cmd.a0 = dst + Offsets::Variant::Storage;
        gate::call_many({ cmd });
    }
    std::uintptr_t copy = 0;
    if (!io().read(mgr, copy) || copy < module() || copy >= module() + module_size()) return false;
    const std::uint64_t head[2] = { type, mgr };
    const std::uint8_t zero[0x40]{};
    std::uint64_t ret = 0;
    return io().write_bytes(dst, head, sizeof(head)) && io().write_bytes(dst + Offsets::Variant::Storage, zero, sizeof(zero)) &&
        io().write_bytes(src, raw, sizeof(raw)) && gate::call(copy, src, dst + Offsets::Variant::Storage, 0, 0, &ret);
}

bool engine_set_attr(lua_State* L, std::uint64_t inst, const char* name, int idx) {
    std::uintptr_t fn = 0;
    std::uintptr_t self = 0;
    std::string type;
    if (!reflect::method(inst, "SetAttribute", fn, self, type)) return false;
    if (type.find("basic_string") == std::string::npos || type.find("Variant") == std::string::npos) return false;
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t base = gate::scratch() + 0x200;
    const std::uint8_t blank[Offsets::Variant::Size]{};
    const std::size_t len = std::strlen(name);
    std::uint8_t str[0x20]{};
    std::uint64_t cap = 15;
    const std::uint64_t nlen = len;
    if (len < 16) std::memcpy(str, name, len);
    else {
        const std::uint64_t ptr = base + 0x300;
        std::memcpy(str, &ptr, 8);
        cap = len;
        if (!io().write_bytes(base + 0x300, name, len + 1)) return false;
    }
    std::memcpy(str + 0x10, &nlen, 8);
    std::memcpy(str + 0x18, &cap, 8);
    if (!io().write_bytes(base, str, sizeof(str)) || !io().write_bytes(base + 0x20, blank, sizeof(blank))) return false;
    if (!pack_attr(L, idx, base + 0x20, base + 0x80)) return false;
    std::uint64_t ret = 0;
    return gate::call(fn, self, base, base + 0x20, 0, &ret);
}

bool set_name(std::uint64_t inst, const std::string& text) {
    std::uintptr_t container = 0;
    if (!io().read(inst + Offsets::Instance::NameContainer, container) || !plausible(container)) return false;
    const std::uintptr_t field = container + Offsets::Instance::Name;
    const std::uint64_t len = text.size();
    if (len < 16) {
        char buf[16]{};
        std::memcpy(buf, text.data(), text.size());
        const std::uint64_t cap = 15;
        return io().write_bytes(field, buf, sizeof(buf)) && io().write_bytes(field + 0x10, &len, 8) && io().write_bytes(field + 0x18, &cap, 8);
    }
    std::uint64_t heap = 0;
    if (!gate::call(module() + Offsets::Alloc::Malloc, len + 1, 0, 0, 0, &heap) || !plausible((std::uintptr_t)heap)) return false;
    return io().write_bytes(heap, text.c_str(), (std::size_t)len + 1) && io().write_bytes(field, &heap, 8) &&
        io().write_bytes(field + 0x10, &len, 8) && io().write_bytes(field + 0x18, &len, 8);
}

bool set_parent(std::uint64_t inst, std::uint64_t parent) {
    std::uint64_t ret = 0;
    return gate::call(module() + Offsets::Instance::SetParent, inst, parent, 0, 0, &ret);
}

int inst_tostring(lua_State* L) {
    std::string cls;
    std::string name;
    const Inst* u = check(L, 1);
    read_class(u->addr, cls);
    read_name(u->addr, name);
    lua_pushfstring(L, "%s %s", cls.c_str(), name.c_str());
    return 1;
}

int inst_eq(lua_State* L) {
    const Inst* a = static_cast<const Inst*>(luaL_testudata(L, 1, k_mt));
    const Inst* b = static_cast<const Inst*>(luaL_testudata(L, 2, k_mt));
    lua_pushboolean(L, a && b && a->addr == b->addr);
    return 1;
}

bool engine_get_attr(std::uint64_t inst, const char* name, variant::Value& out) {
    std::uintptr_t fn = 0;
    std::uintptr_t self = 0;
    std::string type;
    if (!reflect::method(inst, "GetAttribute", fn, self, type) || type.find("StringView") == std::string::npos) return false;
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t base = gate::scratch() + 0x200;
    const std::size_t len = std::strlen(name);
    if (len > 0x80) return false;
    const std::uint64_t view[2] = { base + 0x80, len };
    const std::uint8_t zero[0x60]{};
    if (!io().write_bytes(base + 0x80, name, len + 1) || !io().write_bytes(base, view, sizeof(view)) || !io().write_bytes(base + 0x20, zero, sizeof(zero))) return false;
    std::uint64_t ret = 0;
    if (!gate::call(fn, self, base + 0x20, base, 0, &ret)) return false;
    std::uint8_t local[Offsets::Variant::Size]{};
    if (!io().read_bytes(base + 0x20, local, sizeof(local))) return false;
    variant::decode(local, out);
    const std::uintptr_t free = variant::destroy_fn(local);
    if (free) {
        gate::Cmd cmd;
        cmd.fn = free;
        cmd.a0 = base + 0x20 + Offsets::Variant::Storage;
        gate::call_many({ cmd });
    }
    return true;
}

int m_get_attribute(lua_State* L) {
    const std::uint64_t inst = check(L, 1)->addr;
    const char* name = luaL_checkstring(L, 2);
    variant::Value value;
    if (engine_get_attr(inst, name, value)) {
        variant::push(L, value);
        return 1;
    }
    std::uintptr_t variant = 0;
    if (!each_attr(inst, name, variant)) {
        lua_pushnil(L);
        return 1;
    }
    std::uint8_t local[Offsets::Variant::Size]{};
    if (!io().read_bytes(variant, local, sizeof(local))) {
        lua_pushnil(L);
        return 1;
    }
    variant::decode(local, value);
    variant::push(L, value);
    return 1;
}

int m_set_attribute(lua_State* L) {
    const std::uint64_t inst = check(L, 1)->addr;
    const char* name = luaL_checkstring(L, 2);
    std::uintptr_t variant = 0;
    if (each_attr(inst, name, variant)) {
        std::lock_guard<std::mutex> lock(gate::scratch_lock());
        lua_pushboolean(L, pack_attr(L, 3, variant, gate::scratch() + 0x200));
        return 1;
    }
    lua_pushboolean(L, engine_set_attr(L, inst, name, 3));
    return 1;
}

std::uintptr_t attr_store(std::uint64_t inst) {
    std::uintptr_t comp = 0;
    if (!io().read(inst + Offsets::Instance::ComponentMap, comp) || !plausible(comp)) return 0;
    std::uint16_t id = 0;
    if (!io().read(module() + Offsets::Instance::AttributeComponent, id) || !id) return 0;
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    if (!io().read(comp, begin) || !io().read(comp + 8, end)) return 0;
    if (!plausible(begin) || end < begin || end - begin > 0x4000 || ((end - begin) & 0xF)) return 0;
    for (std::uintptr_t slot = begin; slot + 16 <= end; slot += 16) {
        std::uint16_t got = 0;
        std::uintptr_t map = 0;
        if (!io().read(slot + 8, got) || got != id || !io().read(slot, map) || !plausible(map)) continue;
        return map;
    }
    return 0;
}

int m_get_attributes(lua_State* L) {
    const std::uint64_t inst = check(L, 1)->addr;
    lua_newtable(L);
    const std::uintptr_t map = attr_store(inst);
    if (!map) return 1;
    std::uint32_t kind = 1;
    std::uintptr_t begin = 0;
    std::uint32_t count = 0;
    if (!io().read(map, kind) || kind != 0 || !io().read(map + 8, begin) || !io().read(map + 16, count)) return 1;
    if (!plausible(begin) || count > 64) return 1;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uintptr_t rec = begin + (std::uintptr_t)i * 0x58;
        std::uintptr_t str = 0;
        std::string key;
        if (!io().read(rec, str) || !plausible(str) || !read_sso(str, key) || key.empty()) continue;
        std::uint8_t local[Offsets::Variant::Size]{};
        if (!io().read_bytes(rec + 8, local, sizeof(local))) continue;
        variant::Value value;
        variant::decode(local, value);
        if (value.kind == variant::Value::Kind::nil) continue;
        lua_pushlstring(L, key.data(), key.size());
        variant::push(L, value);
        lua_rawset(L, -3);
    }
    return 1;
}

int m_destroy(lua_State* L) {
    std::uint64_t ret = 0;
    if (!gate::call(module() + Offsets::Instance::Destroy, check(L, 1)->addr, 0, 0, 0, &ret))
        return luaL_error(L, "Destroy failed: %s", gate::status());
    return 0;
}

int m_children(lua_State* L) {
    std::vector<std::uint64_t> kids;
    children(check(L, 1)->addr, kids);
    lua_createtable(L, (int)kids.size(), 0);
    for (std::size_t i = 0; i < kids.size(); ++i) {
        push_inst(L, kids[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

int m_find_first_child(lua_State* L) {
    push_inst(L, find_child(check(L, 1)->addr, luaL_checkstring(L, 2), false, lua_toboolean(L, 3) != 0));
    return 1;
}

int m_find_first_child_of_class(lua_State* L) {
    push_inst(L, find_child(check(L, 1)->addr, luaL_checkstring(L, 2), true, false));
    return 1;
}

int m_get_service(lua_State* L) {
    push_inst(L, find_child(check(L, 1)->addr, luaL_checkstring(L, 2), true, false));
    return 1;
}

int m_is_a(lua_State* L) {
    std::string cls;
    lua_pushboolean(L, read_class(check(L, 1)->addr, cls) && cls == luaL_checkstring(L, 2));
    return 1;
}

int m_players(lua_State* L) {
    std::vector<std::uint64_t> kids;
    children(check(L, 1)->addr, kids);
    std::vector<std::uint64_t> players;
    for (std::uint64_t k : kids) {
        std::string cls;
        if (read_class(k, cls) && cls == "Player") players.push_back(k);
    }
    if (players.empty()) players = kids;
    lua_createtable(L, (int)players.size(), 0);
    for (std::size_t i = 0; i < players.size(); ++i) {
        push_inst(L, players[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

void descendants(std::uint64_t inst, std::vector<std::uint64_t>& out, int depth) {
    if (depth > 32 || out.size() > 20000) return;
    std::vector<std::uint64_t> kids;
    if (!children(inst, kids)) return;
    for (std::uint64_t k : kids) {
        out.push_back(k);
        descendants(k, out, depth + 1);
    }
}

int m_descendants(lua_State* L) {
    std::vector<std::uint64_t> all;
    descendants(check(L, 1)->addr, all, 0);
    lua_createtable(L, (int)all.size(), 0);
    for (std::size_t i = 0; i < all.size(); ++i) {
        push_inst(L, all[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

int m_is_descendant(lua_State* L) {
    const std::uint64_t self = check(L, 1)->addr;
    std::uint64_t other = 0;
    if (!read_instance(L, 2, other)) return luaL_error(L, "IsDescendantOf expects an Instance");
    std::uint64_t cur = parent_of(self);
    for (int i = 0; cur && i < 64; ++i) {
        if (cur == other) {
            lua_pushboolean(L, 1);
            return 1;
        }
        cur = parent_of(cur);
    }
    lua_pushboolean(L, 0);
    return 1;
}

int m_ancestor(lua_State* L) {
    const char* name = luaL_checkstring(L, 2);
    std::uint64_t cur = parent_of(check(L, 1)->addr);
    for (int i = 0; cur && i < 64; ++i) {
        std::string got;
        if (read_name(cur, got) && got == name) {
            push_inst(L, cur);
            return 1;
        }
        cur = parent_of(cur);
    }
    lua_pushnil(L);
    return 1;
}

int m_ancestor_class(lua_State* L) {
    const char* name = luaL_checkstring(L, 2);
    std::uint64_t cur = parent_of(check(L, 1)->addr);
    for (int i = 0; cur && i < 64; ++i) {
        std::string got;
        if (read_class(cur, got) && got == name) {
            push_inst(L, cur);
            return 1;
        }
        cur = parent_of(cur);
    }
    lua_pushnil(L);
    return 1;
}

int m_clear_children(lua_State* L) {
    std::vector<std::uint64_t> kids;
    children(check(L, 1)->addr, kids);
    for (std::uint64_t k : kids) {
        std::uint64_t ret = 0;
        gate::call(module() + Offsets::Instance::Destroy, k, 0, 0, 0, &ret);
    }
    return 0;
}

int m_http_get(lua_State* L) { return net::http_get(L); }

int m_full_name(lua_State* L) {
    std::string path;
    std::uint64_t cur = check(L, 1)->addr;
    for (int i = 0; cur && i < 64; ++i) {
        std::string name;
        read_name(cur, name);
        path = path.empty() ? name : name + "." + path;
        cur = parent_of(cur);
    }
    lua_pushlstring(L, path.data(), path.size());
    return 1;
}

bool is_part(const std::string& cls) {
    static const char* const names[] = {
        "Part", "MeshPart", "WedgePart", "CornerWedgePart", "TrussPart", "SpawnLocation", "Seat", "VehicleSeat",
        "UnionOperation", "NegateOperation", "IntersectOperation",
    };
    for (const char* name : names)
        if (cls == name) return true;
    return false;
}

std::uintptr_t primitive_of(std::uint64_t inst) {
    std::uintptr_t prim = 0;
    io().read(inst + Offsets::BasePart::Primitive, prim);
    return plausible(prim) ? prim : 0;
}

struct VecProp {
    const char* name;
    std::uintptr_t offset;
};

struct FlagProp {
    const char* name;
    std::uint8_t mask;
};

const VecProp k_vecs[] = {
    { "Position", Offsets::Primitive::Position },
    { "Size", Offsets::Primitive::Size },
    { "AssemblyLinearVelocity", Offsets::Primitive::AssemblyLinearVelocity },
};

const FlagProp k_flags[] = {
    { "Anchored", (std::uint8_t)Offsets::PrimitiveFlags::Anchored },
    { "CanCollide", (std::uint8_t)Offsets::PrimitiveFlags::CanCollide },
    { "CanTouch", (std::uint8_t)Offsets::PrimitiveFlags::CanTouch },
    { "CanQuery", (std::uint8_t)Offsets::PrimitiveFlags::CanQuery },
};

bool part_get(lua_State* L, std::uint64_t inst, const char* key) {
    const std::uintptr_t prim = primitive_of(inst);
    if (!prim) return false;
    for (const VecProp& p : k_vecs) {
        if (std::strcmp(key, p.name) != 0) continue;
        float v[3]{};
        io().read_bytes(prim + p.offset, v, sizeof(v));
        push_vector(L, v[0], v[1], v[2]);
        return true;
    }
    for (const FlagProp& f : k_flags) {
        if (std::strcmp(key, f.name) != 0) continue;
        std::uint8_t bits = 0;
        io().read(prim + Offsets::Primitive::Flags, bits);
        lua_pushboolean(L, (bits & f.mask) != 0);
        return true;
    }
    if (!std::strcmp(key, "Transparency")) {
        float t = 0.f;
        io().read(inst + Offsets::BasePart::Transparency, t);
        lua_pushnumber(L, t);
        return true;
    }
    if (!std::strcmp(key, "CFrame")) {
        float m[12]{};
        io().read_bytes(prim + Offsets::Primitive::CFrame, m, sizeof(m));
        push_cframe(L, m);
        return true;
    }
    const bool right = !std::strcmp(key, "RightVector");
    const bool up = !std::strcmp(key, "UpVector");
    const bool look = !std::strcmp(key, "LookVector");
    if (!right && !up && !look) return false;
    float m[9]{};
    io().read_bytes(prim + Offsets::Primitive::Rotation, m, sizeof(m));
    const int col = right ? 0 : up ? 1 : 2;
    const float sign = look ? -1.f : 1.f;
    push_vector(L, sign * m[col], sign * m[3 + col], sign * m[6 + col]);
    return true;
}

bool part_set(lua_State* L, std::uint64_t inst, const char* key, int idx) {
    const std::uintptr_t prim = primitive_of(inst);
    if (!prim) return false;
    // The engine setters tell the physics world, a raw write does not and the touch never starts.
    if (!std::strcmp(key, "Size") || !std::strcmp(key, "CanCollide")) return false;
    for (const VecProp& p : k_vecs) {
        if (std::strcmp(key, p.name) != 0) continue;
        float v[3]{};
        if (!read_vector(L, idx, v)) luaL_error(L, "%s expects a Vector3", key);
        io().write_bytes(prim + p.offset, v, sizeof(v));
        return true;
    }
    for (const FlagProp& f : k_flags) {
        if (std::strcmp(key, f.name) != 0) continue;
        std::uint8_t bits = 0;
        io().read(prim + Offsets::Primitive::Flags, bits);
        bits = lua_toboolean(L, idx) ? (std::uint8_t)(bits | f.mask) : (std::uint8_t)(bits & ~f.mask);
        io().write_bytes(prim + Offsets::Primitive::Flags, &bits, sizeof(bits));
        return true;
    }
    if (!std::strcmp(key, "Transparency")) {
        const float t = (float)luaL_checknumber(L, idx);
        io().write_bytes(inst + Offsets::BasePart::Transparency, &t, sizeof(t));
        return true;
    }
    if (!std::strcmp(key, "CFrame")) {
        float m[12]{};
        if (!read_cframe(L, idx, m)) luaL_error(L, "CFrame expects a CFrame");
        std::uintptr_t link = 0;
        io().read(prim + Offsets::Primitive::Link, link);
        if (link) return false;
        io().write_bytes(prim + Offsets::Primitive::CFrame, m, sizeof(m));
        io().write_bytes(prim + Offsets::Primitive::CFrameAlt, m, sizeof(m));
        std::uint32_t ver = 0;
        io().read(prim + Offsets::Primitive::Version, ver);
        ++ver;
        io().write_bytes(prim + Offsets::Primitive::Version, &ver, sizeof(ver));
        std::uintptr_t body = 0;
        if (io().read(prim + Offsets::Primitive::Body, body) && plausible(body)) {
            const std::uint32_t wake = 2;
            io().write_bytes(body, &wake, sizeof(wake));
        }
        std::uintptr_t node = 0;
        std::uintptr_t nvt = 0;
        std::uintptr_t cluster = 0;
        if (io().read(inst + Offsets::BasePart::ClusterNode, node) && plausible(node) && io().read(node, nvt) && nvt == module() + Offsets::PartCluster::VTableRva &&
            io().read(node + Offsets::PartCluster::Cluster, cluster) && plausible(cluster)) {
            // Update copies the primitive CFrame into the binding and returns early if they already match
            std::uint64_t ret = 0;
            if (!gate::call(module() + Offsets::PartCluster::Update, node, 0, 0, 0, &ret)) return false;
        }
        return true;
    }
    return false;
}

bool object_get(lua_State* L, std::uint64_t inst, const std::string& cls, const char* key) {
    std::uintptr_t offset = 0;
    if (cls == "Players" && !std::strcmp(key, "LocalPlayer")) offset = Offsets::Players::LocalPlayer;
    else if (cls == "Player" && !std::strcmp(key, "Character")) offset = Offsets::Player::Character;
    else if (cls == "Workspace" && !std::strcmp(key, "CurrentCamera")) offset = Offsets::Workspace::CurrentCamera;
    else if (cls == "Humanoid" && (!std::strcmp(key, "Health") || !std::strcmp(key, "MaxHealth"))) {
        float hp = 0.f;
        io().read(inst + (key[0] == 'H' ? Offsets::Humanoid::Health : Offsets::Humanoid::MaxHealth), hp);
        lua_pushnumber(L, hp);
        return true;
    }
    else if (!std::strcmp(key, "Value") && cls.size() > 5 && !cls.compare(cls.size() - 5, 5, "Value")) {
        const std::uintptr_t f = inst + Offsets::Misc::Value;
        if (cls == "BoolValue") {
            std::uint8_t v = 0;
            io().read(f, v);
            lua_pushboolean(L, v != 0);
        } else if (cls == "IntValue") {
            std::int32_t v = 0;
            io().read(f, v);
            lua_pushinteger(L, v);
        } else if (cls == "NumberValue") {
            double v = 0;
            io().read(f, v);
            lua_pushnumber(L, v);
        } else if (cls == "StringValue") {
            std::string s;
            read_string(f, s);
            lua_pushlstring(L, s.data(), s.size());
        } else if (cls == "ObjectValue") {
            std::uintptr_t target = 0;
            io().read(f, target);
            push_inst(L, plausible(target) ? target : 0);
        } else if (cls == "Vector3Value") {
            float v[3]{};
            io().read_bytes(f, v, sizeof(v));
            push_vector(L, v[0], v[1], v[2]);
        } else return false;
        return true;
    }
    else return false;
    std::uintptr_t target = 0;
    io().read(inst + offset, target);
    push_inst(L, plausible(target) ? target : 0);
    return true;
}

bool camera_get(lua_State* L, std::uint64_t inst, const std::string& cls, const char* key) {
    if (cls != "Camera") return false;
    if (!std::strcmp(key, "Position")) {
        float v[3]{};
        io().read_bytes(inst + Offsets::Camera::Position, v, sizeof(v));
        push_vector(L, v[0], v[1], v[2]);
        return true;
    }
    if (!std::strcmp(key, "FieldOfView")) {
        float f = 0.f;
        io().read(inst + Offsets::Camera::FieldOfView, f);
        lua_pushnumber(L, f * 57.29577951308232);
        return true;
    }
    if (!std::strcmp(key, "ViewportSize")) {
        float v[2]{};
        io().read_bytes(inst + Offsets::Camera::ViewportSize, v, sizeof(v));
        push_vec2(L, v[0], v[1]);
        return true;
    }
    if (!std::strcmp(key, "CFrame")) {
        float m[12]{};
        io().read_bytes(inst + Offsets::Camera::CFrame, m, sizeof(m));
        push_cframe(L, m);
        return true;
    }
    const bool right = !std::strcmp(key, "RightVector");
    const bool up = !std::strcmp(key, "UpVector");
    const bool look = !std::strcmp(key, "LookVector");
    if (!right && !up && !look) return false;
    float m[9]{};
    io().read_bytes(inst + Offsets::Camera::Rotation, m, sizeof(m));
    const int col = right ? 0 : up ? 1 : 2;
    const float sign = look ? -1.f : 1.f;
    push_vector(L, sign * m[col], sign * m[3 + col], sign * m[6 + col]);
    return true;
}

int inst_index(lua_State* L) {
    const Inst* u = check(L, 1);
    const char* key = luaL_checkstring(L, 2);
    lua_pushstring(L, key);
    lua_setfield(L, LUA_REGISTRYINDEX, "cheat.namecall");
    std::string text;
    if (!std::strcmp(key, "ClassName")) {
        read_class(u->addr, text);
        lua_pushlstring(L, text.data(), text.size());
        return 1;
    }
    if (!std::strcmp(key, "Name")) {
        read_name(u->addr, text);
        lua_pushlstring(L, text.data(), text.size());
        return 1;
    }
    if (!std::strcmp(key, "Parent")) {
        push_inst(L, parent_of(u->addr));
        return 1;
    }
    read_class(u->addr, text);
    if (object_get(L, u->addr, text, key) || camera_get(L, u->addr, text, key) || (is_part(text) && part_get(L, u->addr, key))) return 1;
    lua_getfield(L, lua_upvalueindex(1), key);
    if (!lua_isnil(L, -1)) return 1;
    if (signal::index(L, u->addr, key) || typed::index(L, u->addr, key) || remote::index(L, u->addr, key) || ray::index(L, u->addr, key) || props::get(L, u->addr, key)) return 1;
    if (cheat::luavm::render_step::index(L, u->addr, text, key)) return 1;
    push_inst(L, find_child(u->addr, key, false, false));
    return 1;
}

int inst_newindex(lua_State* L) {
    const Inst* u = check(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Parent")) {
        const Inst* p = lua_isnil(L, 3) ? nullptr : check(L, 3);
        if (!set_parent(u->addr, p ? p->addr : 0)) return luaL_error(L, "Parent failed: %s", gate::status());
        return 0;
    }
    if (!std::strcmp(key, "Name")) {
        if (!set_name(u->addr, luaL_checkstring(L, 3))) return luaL_error(L, "Name failed: %s", gate::status());
        signal::changed(L, u->addr, key);
        return 0;
    }
    std::string cls;
    read_class(u->addr, cls);
    if (cls == "Camera" && !std::strcmp(key, "CFrame")) {
        float m[12]{};
        if (!read_cframe(L, 3, m)) return luaL_error(L, "CFrame expects a CFrame");
        if (!io().write_bytes(u->addr + Offsets::Camera::CFrame, m, sizeof(m))) return luaL_error(L, "CFrame failed");
        return 0;
    }
    if (is_part(cls) && part_set(L, u->addr, key, 3)) {
        signal::changed(L, u->addr, key);
        return 0;
    }
    if (props::set(L, u->addr, key, 3)) {
        if (!g_batch.on) signal::changed(L, u->addr, key);
        return 0;
    }
    return luaL_error(L, "cannot set %s", key);
}

int l_new(lua_State* L) {
    const char* cls = luaL_checkstring(L, 1);
    const Inst* parent = lua_isnoneornil(L, 2) ? nullptr : check(L, 2);
    const std::uintptr_t creator = reflect::creator(cls);
    if (!creator) return luaL_error(L, "Instance.new: unknown class %s", cls);
    std::uintptr_t vtable = 0;
    std::uintptr_t create_fn = 0;
    std::uintptr_t creatable_fn = 0;
    if (!io().read(creator, vtable) || !io().read(vtable + Offsets::Instance::Creator_create, create_fn) ||
        !io().read(vtable + Offsets::Instance::Creator_isCreatable, creatable_fn))
        return luaL_error(L, "Instance.new: bad creator for %s", cls);
    std::uint64_t ok = 0;
    if (!gate::call(creatable_fn, creator, 0, 0, 0, &ok)) return luaL_error(L, "Instance.new: gate %s", gate::status());
    if (!(ok & 0xFF)) return luaL_error(L, "Instance.new: %s is not creatable", cls);
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t out = gate::scratch();
    const std::uint8_t zero[16]{};
    io().write_bytes(out, zero, sizeof(zero));
    std::uint64_t ret = 0;
    if (!gate::call(create_fn, creator, out, 0, 0, &ret)) return luaL_error(L, "Instance.new: gate %s", gate::status());
    std::uint64_t inst = 0;
    io().read(out, inst);
    if (!plausible((std::uintptr_t)inst)) return luaL_error(L, "Instance.new: %s was not created", cls);
    if (parent && !set_parent(inst, parent->addr)) return luaL_error(L, "Instance.new: parent failed: %s", gate::status());
    push_inst(L, inst);
    return 1;
}

const std::uint8_t k_paint[] = {
    0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x48,0x83,0xEC,0x28,0x4C,0x8B,0xE1,
    0x4C,0x8B,0x29,0x4D,0x33,0xF6,0x4D,0x3B,0xF5,0x0F,0x83,0xD3,0x00,0x00,0x00,0x49,
    0x8B,0xC6,0x48,0x6B,0xC0,0x50,0x49,0x8D,0xB4,0x24,0x80,0x00,0x00,0x00,0x48,0x03,
    0xF0,0x48,0xC7,0x46,0x10,0x00,0x00,0x00,0x00,0x48,0xC7,0x46,0x18,0x00,0x00,0x00,
    0x00,0x49,0x8B,0x4C,0x24,0x10,0x48,0x8D,0x56,0x10,0x4D,0x33,0xC0,0x4D,0x33,0xC9,
    0x41,0xFF,0x54,0x24,0x08,0x48,0x8B,0x5E,0x10,0x48,0x85,0xDB,0x0F,0x84,0x88,0x00,
    0x00,0x00,0x49,0x8B,0x4C,0x24,0x28,0x48,0x8B,0xD3,0x4C,0x8B,0xC6,0x4D,0x33,0xC9,
    0x41,0xFF,0x54,0x24,0x20,0x49,0x8B,0x4C,0x24,0x38,0x48,0x8B,0xD3,0x4C,0x8D,0x46,
    0x20,0x4D,0x33,0xC9,0x41,0xFF,0x54,0x24,0x30,0x49,0x8B,0x4C,0x24,0x48,0x48,0x8B,
    0xD3,0x4C,0x8D,0x46,0x2C,0x4D,0x33,0xC9,0x41,0xFF,0x54,0x24,0x40,0x49,0x8B,0x4C,
    0x24,0x58,0x48,0x8B,0xD3,0x4C,0x8D,0x46,0x38,0x4D,0x33,0xC9,0x41,0xFF,0x54,0x24,
    0x50,0x49,0x8B,0x4C,0x24,0x68,0x48,0x8B,0xD3,0x4C,0x8D,0x46,0x3C,0x4D,0x33,0xC9,
    0x41,0xFF,0x54,0x24,0x60,0x49,0x8B,0x4C,0x24,0x78,0x48,0x8B,0xD3,0x4C,0x8D,0x46,
    0x40,0x4D,0x33,0xC9,0x41,0xFF,0x54,0x24,0x70,0x48,0x8B,0xCB,0x48,0x8B,0x16,0x4D,
    0x33,0xC0,0x4D,0x33,0xC9,0x41,0xFF,0x54,0x24,0x18,0x49,0xFF,0xC6,0xE9,0x24,0xFF,
    0xFF,0xFF,0x48,0x83,0xC4,0x28,0x41,0x5E,0x41,0x5D,0x41,0x5C,0x5F,0x5E,0x5B,0xC3,
};

struct ChamFn { std::uintptr_t fn = 0; std::uintptr_t acc = 0; };
ChamFn cham_fn[6];
std::uintptr_t cham_creator = 0;
std::uintptr_t cham_create = 0;
std::uintptr_t cham_stub = 0;
std::uintptr_t cham_block = 0;

bool in_code(std::uintptr_t p) { return p >= module() && p < module() + module_size(); }

bool setter(std::uint64_t inst, const char* name, ChamFn& out) {
    reflect::Member m;
    if (!reflect::member(inst, name, m)) return false;
    out.acc = reflect::accessor(m);
    std::uintptr_t vt = 0;
    if (!out.acc || !io().read(out.acc, vt) || !io().read(vt + Offsets::Reflection::AccessorSet, out.fn)) return false;
    return in_code(out.fn);
}

bool has_box(std::uint64_t inst) {
    std::vector<std::uint64_t> kids;
    if (!children(inst, kids)) return false;
    for (std::uint64_t k : kids) {
        std::string cls;
        if (read_class(k, cls) && cls == "BoxHandleAdornment") return true;
    }
    return false;
}

void take_part(std::uint64_t inst, std::vector<std::uint64_t>& out) {
    if (out.size() >= 40) return;
    std::string cls;
    std::string name;
    read_class(inst, cls);
    read_name(inst, name);
    if (!is_part(cls) || name == "HumanoidRootPart" || has_box(inst)) return;
    float t = 1.f;
    io().read(inst + Offsets::BasePart::Transparency, t);
    if (t < 1.f && primitive_of(inst)) out.push_back(inst);
}

void collect(std::uint64_t inst, int depth, std::vector<std::uint64_t>& out) {
    if (depth > 6 || out.size() >= 40) return;
    if (depth == 0) take_part(inst, out);
    std::vector<std::uint64_t> kids;
    if (!children(inst, kids)) return;
    for (std::uint64_t k : kids) {
        if (out.size() >= 40) return;
        take_part(k, out);
        collect(k, depth + 1, out);
    }
}

const char* bind_cham() {
    if (cham_fn[0].fn && cham_create && cham_stub) return nullptr;
    if (!gate::ready()) return gate::status();
    const std::uintptr_t who = reflect::creator("BoxHandleAdornment");
    if (!who) return "no creator";
    std::uintptr_t vt = 0;
    std::uintptr_t cfn = 0;
    std::uintptr_t check_fn = 0;
    if (!io().read(who, vt) || !io().read(vt + Offsets::Instance::Creator_create, cfn) || !io().read(vt + Offsets::Instance::Creator_isCreatable, check_fn))
        return "bad creator";
    std::uint64_t ok = 0;
    if (!gate::call(check_fn, who, 0, 0, 0, &ok) || !(ok & 0xFF)) return "not creatable";
    std::uint64_t probe = 0;
    {
        std::lock_guard<std::mutex> lock(gate::scratch_lock());
        const std::uintptr_t out = gate::scratch();
        const std::uint8_t zero[16]{};
        io().write_bytes(out, zero, sizeof(zero));
        std::uint64_t ret = 0;
        if (!gate::call(cfn, who, out, 0, 0, &ret)) return "create";
        io().read(out, probe);
    }
    if (!plausible((std::uintptr_t)probe)) return "create";
    const char* names[] = { "Adornee", "Size", "Color3", "Transparency", "Shading", "AlwaysOnTop" };
    bool all = true;
    for (int i = 0; i < 6; ++i)
        if (!setter(probe, names[i], cham_fn[i])) all = false;
    std::uint64_t ret = 0;
    gate::call(module() + Offsets::Instance::Destroy, probe, 0, 0, 0, &ret);
    if (!all) return "setter";
    if (!cham_stub) {
        cham_stub = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        cham_block = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!cham_stub || !cham_block || !io().write_bytes(cham_stub, k_paint, sizeof(k_paint))) return "stub";
    }
    cham_creator = who;
    cham_create = cfn;
    return nullptr;
}

bool paint_one(std::uint64_t part) {
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t buf = gate::scratch();
    if (!buf) return false;
    std::uint8_t zero[16]{};
    io().write_bytes(buf, zero, sizeof(zero));
    std::uint64_t ret = 0;
    if (!gate::call(cham_create, cham_creator, buf, 0, 0, &ret)) return false;
    std::uint64_t inst = 0;
    io().read(buf, inst);
    if (!plausible((std::uintptr_t)inst)) return false;
    const std::uintptr_t val = buf + 0x40;
    auto put = [&](int i, const void* data, std::size_t n) {
        io().write_bytes(val, data, n);
        std::uint64_t r = 0;
        return gate::call(cham_fn[i].fn, cham_fn[i].acc, inst, val, 0, &r);
    };
    float sz[3]{};
    io().read_bytes(primitive_of(part) + Offsets::Primitive::Size, sz, sizeof(sz));
    sz[0] += 0.03f;
    sz[1] += 0.03f;
    sz[2] += 0.03f;
    const float color[3] = { 2.4f, 2.6f, 3.2f };
    const float trans = -0.65f;
    const std::int32_t shade = 3;
    const std::uint8_t ontop = 1;
    if (!put(0, &part, 8) || !put(1, sz, sizeof(sz)) || !put(2, color, sizeof(color))) return false;
    if (!put(3, &trans, sizeof(trans)) || !put(4, &shade, sizeof(shade)) || !put(5, &ontop, sizeof(ontop))) return false;
    if (!gate::call(module() + Offsets::Instance::SetParent, inst, part, 0, 0, &ret)) return false;
    set_name(inst, "Lit");
    return true;
}

bool find_raw(std::uint64_t inst, int depth, std::uint64_t& out) {
    if (depth > 6) return false;
    std::vector<std::uint64_t> kids;
    if (!children(inst, kids)) return false;
    for (std::uint64_t k : kids) {
        std::string cls;
        std::string name;
        read_class(k, cls);
        read_name(k, name);
        if (cls == "BoxHandleAdornment" && name != "Lit") {
            out = k;
            return true;
        }
        if (find_raw(k, depth + 1, out)) return true;
    }
    return false;
}

bool dim_one(std::uint64_t inst) {
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t buf = gate::scratch();
    if (!buf) return false;
    const std::uintptr_t val = buf + 0x40;
    auto put = [&](int i, const void* data, std::size_t n) {
        io().write_bytes(val, data, n);
        std::uint64_t r = 0;
        return gate::call(cham_fn[i].fn, cham_fn[i].acc, inst, val, 0, &r);
    };
    const float color[3] = { 2.4f, 2.6f, 3.2f };
    const float trans = -0.65f;
    if (!put(2, color, sizeof(color)) || !put(3, &trans, sizeof(trans))) return false;
    set_name(inst, "Lit");
    return true;
}

struct Head {
    std::uint64_t n, create_fn, creator, parent_fn;
    std::uint64_t afn, aacc, sfn, sacc, cfn, cacc, tfn, tacc, hfn, hacc, ofn, oacc;
};

struct Item {
    std::uint64_t part;
    std::uint64_t unused;
    std::uint64_t out;
    std::uint64_t out_hi;
    float size[3];
    float color[3];
    float trans;
    std::int32_t shade;
    std::uint8_t ontop;
    std::uint8_t tail[15];
};

bool paint_batch(const std::vector<std::uint64_t>& parts) {
    const int n = (int)parts.size() > 8 ? 8 : (int)parts.size();
    if (!n || !cham_stub || !cham_block) return false;
    Head head{};
    head.n = (std::uint64_t)n;
    head.create_fn = cham_create;
    head.creator = cham_creator;
    head.parent_fn = module() + Offsets::Instance::SetParent;
    head.afn = cham_fn[0].fn; head.aacc = cham_fn[0].acc;
    head.sfn = cham_fn[1].fn; head.sacc = cham_fn[1].acc;
    head.cfn = cham_fn[2].fn; head.cacc = cham_fn[2].acc;
    head.tfn = cham_fn[3].fn; head.tacc = cham_fn[3].acc;
    head.hfn = cham_fn[4].fn; head.hacc = cham_fn[4].acc;
    head.ofn = cham_fn[5].fn; head.oacc = cham_fn[5].acc;
    std::vector<std::uint8_t> raw(sizeof(Head) + (std::size_t)n * sizeof(Item));
    std::memcpy(raw.data(), &head, sizeof(head));
    for (int i = 0; i < n; ++i) {
        Item item{};
        item.part = parts[(std::size_t)i];
        float sz[3]{};
        io().read_bytes(primitive_of(parts[(std::size_t)i]) + Offsets::Primitive::Size, sz, sizeof(sz));
        item.size[0] = sz[0] + 0.03f;
        item.size[1] = sz[1] + 0.03f;
        item.size[2] = sz[2] + 0.03f;
        item.color[0] = 2.4f;
        item.color[1] = 2.6f;
        item.color[2] = 3.2f;
        item.trans = -0.65f;
        item.shade = 3;
        item.ontop = 1;
        std::memcpy(raw.data() + sizeof(Head) + (std::size_t)i * sizeof(Item), &item, sizeof(item));
    }
    if (!io().write_bytes(cham_block, raw.data(), raw.size())) return false;
    std::uint64_t ret = 0;
    if (!gate::call(cham_stub, cham_block, 0, 0, 0, &ret)) return false;
    for (int i = 0; i < n; ++i) {
        std::uint64_t inst = 0;
        io().read(cham_block + sizeof(Head) + (std::size_t)i * sizeof(Item) + 0x10, inst);
        if (plausible((std::uintptr_t)inst)) set_name((std::uint64_t)inst, "Lit");
    }
    return true;
}

int l_cham(lua_State* L) {
    const Inst* u = check(L, 1);
    std::vector<std::uint64_t> parts;
    collect(u->addr, 0, parts);
    if (parts.empty()) {
        lua_pushinteger(L, 0);
        return 1;
    }
    if (const char* err = bind_cham()) return luaL_error(L, "cham: %s", err);
    if (!paint_batch(parts)) return luaL_error(L, "cham: %s", gate::status());
    lua_pushinteger(L, 1);
    return 1;
}
} // namespace

void push_instance(lua_State* L, std::uint64_t addr) { push_inst(L, addr); }

bool read_instance(lua_State* L, int idx, std::uint64_t& out) {
    const Inst* u = static_cast<const Inst*>(luaL_testudata(L, idx, k_mt));
    if (!u) return false;
    out = u->addr;
    return true;
}

void open(lua_State* L) {
    ray::open(L);
    open_enum_material(L);
    signal::open(L);
    cheat::luavm::render_step::open(L);
    lua_pushcfunction(L, batch);
    lua_setglobal(L, "batch");
    static const luaL_Reg methods[] = {
        { "Destroy", m_destroy }, { "GetChildren", m_children }, { "FindFirstChild", m_find_first_child },
        { "WaitForChild", wait_for_child },
        { "FindFirstChildOfClass", m_find_first_child_of_class }, { "GetService", m_get_service },
        { "SetAttribute", m_set_attribute }, { "GetAttribute", m_get_attribute }, { "GetAttributes", m_get_attributes },
        { "IsA", m_is_a }, { "GetFullName", m_full_name },
        { "GetPlayers", m_players }, { "GetDescendants", m_descendants }, { "IsDescendantOf", m_is_descendant },
        { "FindFirstAncestor", m_ancestor }, { "FindFirstAncestorOfClass", m_ancestor_class },
        { "ClearAllChildren", m_clear_children }, { "HttpGet", m_http_get }, { nullptr, nullptr },
    };
    luaL_newmetatable(L, k_mt);
    luaL_newlib(L, methods);
    lua_pushvalue(L, -1);
    lua_pushcclosure(L, inst_index, 1);
    lua_setfield(L, -3, "__index");
    lua_pop(L, 1);
    lua_pushcfunction(L, inst_newindex);
    lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, inst_tostring);
    lua_setfield(L, -2, "__tostring");
    lua_pushcfunction(L, inst_eq);
    lua_setfield(L, -2, "__eq");
    lua_pop(L, 1);

    lua_createtable(L, 0, 1);
    lua_pushcfunction(L, l_new);
    lua_setfield(L, -2, "new");
    lua_setglobal(L, "Instance");
    lua_pushcfunction(L, l_cham);
    lua_setglobal(L, "cham");
    luaL_dostring(L, "function fireproximityprompt(p) p:InputHoldBegin() local d = p.HoldDuration if d and d > 0 then wait(d) end p:InputHoldEnd() end");
    remote::open(L);

    const std::uintptr_t dm = datamodel();
    if (!dm) return;
    std::uintptr_t workspace = 0;
    io().read(dm + Offsets::DataModel::Workspace, workspace);
    push_inst(L, dm);
    lua_setglobal(L, "game");
    push_inst(L, plausible(workspace) ? workspace : 0);
    lua_setglobal(L, "workspace");
}
} // namespace cheat::luavm::game
