#include "gc.h"
#include "../core/link.h"
#include "../game/instance.h"
#include "../game/object.h"
#include "../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cheat::luavm::gc {
namespace {
constexpr const char* k_mt = "cheat.GcTable";
constexpr const char* k_fn = "cheat.GcFunc";
char k_tag;
char k_fn_tag;
char k_proto_tag;
constexpr std::uint8_t tt_string = 6;
constexpr std::uint8_t tt_table = 7;
constexpr std::uint8_t tt_thread = 10;
constexpr std::int32_t tv_bool = 1;
constexpr std::int32_t tv_number = 3;
constexpr std::int32_t tv_vector = 5;
constexpr std::int32_t tv_string = 6;
constexpr std::int32_t tv_table = 7;
constexpr std::int32_t tv_function = 8;
constexpr std::int32_t tv_userdata = 9;
constexpr std::int32_t tv_thread = 10;
constexpr std::size_t k_tv = 16;
constexpr std::size_t k_array_max = 100000;

struct Page {
    std::uintptr_t addr;
    std::uint32_t size;
    std::uint32_t block;
};

struct Table {
    std::uintptr_t node;
    std::uintptr_t array;
    std::int32_t sizearray;
    std::uint8_t lsz;
};

struct Item {
    std::string key;
    bool is_bool;
    double num;
    bool flag;
};

bool vm_ok(std::uintptr_t cand, std::uintptr_t& global) {
    if (!plausible(cand)) return false;
    std::uint8_t tt = 0;
    if (!io().read(cand + Offsets::LuauObject::tt, tt) || tt != tt_thread) return false;
    const std::uintptr_t g_offs[] = { 0x8, 0x18, 0x20, 0x28, 0x30, Offsets::LuaState::Global, 0x40, 0x48, 0x50, 0x58, 0x60, 0x68, 0x70, 0x78, 0x80, 0x88, 0x90 };
    for (std::uintptr_t off : g_offs) {
        std::uintptr_t g = 0;
        std::uintptr_t main = 0;
        if (!io().read(cand + off, g) || !plausible(g)) continue;
        if (io().read(g + Offsets::LuauGlobal::mainthread, main) && main == cand) {
            global = g;
            return true;
        }
    }
    return false;
}

bool take_vm(std::uint64_t kid, std::uintptr_t& vm, std::uintptr_t& global) {
    std::string cls;
    if (!game::read_class(kid, cls) || cls != "ScriptContext") return false;
    const std::uintptr_t slots[] = {
        Offsets::ScriptContext::VmWrapper,
        Offsets::ScriptContext::VmWrapper2,
        Offsets::ScriptContext::VmWrapperBig,
        Offsets::ScriptContext::LuaState,
        Offsets::ScriptContext::LuaStateAlt,
    };
    for (std::uintptr_t slot : slots) {
        std::uint64_t enc = 0;
        if (!io().read(kid + slot, enc) || !enc) continue;
        const std::uintptr_t cands[] = {
            (std::uintptr_t)((std::uint32_t)enc ^ (std::uint32_t)(enc >> 32)),
            (std::uintptr_t)enc,
        };
        for (std::uintptr_t cand : cands) {
            if (!vm_ok(cand, global)) continue;
            vm = cand;
            return true;
        }
    }
    return false;
}

bool find_vm(std::uintptr_t& vm, std::uintptr_t& global) {
    if (!luavm::open()) return false;
    const std::uintptr_t dm = datamodel();
    std::vector<std::uint64_t> kids;
    if (!dm || !game::children(dm, kids)) return false;
    for (std::uint64_t kid : kids) {
        if (take_vm(kid, vm, global)) return true;
        std::vector<std::uint64_t> sub;
        if (!game::children(kid, sub)) continue;
        for (std::uint64_t s : sub)
            if (take_vm(s, vm, global)) return true;
    }
    return false;
}

std::vector<Page> pages(std::uintptr_t global);

void push_global(std::uintptr_t cand, std::vector<std::uintptr_t>& globals) {
    std::uintptr_t global = 0;
    if (!vm_ok(cand, global)) return;
    for (std::uintptr_t g : globals) if (g == global) return;
    globals.push_back(global);
}

void push_vm(std::uint64_t kid, std::vector<std::uintptr_t>& globals) {
    std::string cls;
    if (!game::read_class(kid, cls) || cls != "ScriptContext") return;
    const std::uintptr_t inners[] = { 0x8, 0x10, 0x18, 0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0xd0, 0xe8 };
    for (std::uintptr_t off = 0; off < 0x800; off += 8) {
        std::uint64_t enc = 0;
        if (!io().read(kid + off, enc) || !enc) continue;
        const std::uintptr_t cands[] = {
            (std::uintptr_t)enc,
            (std::uintptr_t)((std::uint32_t)enc ^ (std::uint32_t)(enc >> 32)),
        };
        for (std::uintptr_t cand : cands) {
            push_global(cand, globals);
            for (std::uintptr_t inner : inners) {
                std::uintptr_t nested = 0;
                if (io().read(cand + inner, nested)) push_global(nested, globals);
            }
        }
    }
}

std::vector<Page> all_pages() {
    std::vector<Page> out;
    if (!luavm::open()) return out;
    const std::uintptr_t dm = datamodel();
    std::vector<std::uint64_t> kids;
    if (!dm || !game::children(dm, kids)) return out;
    std::vector<std::uintptr_t> globals;
    for (std::uint64_t kid : kids) {
        push_vm(kid, globals);
        std::vector<std::uint64_t> sub;
        if (!game::children(kid, sub)) continue;
        for (std::uint64_t s : sub) push_vm(s, globals);
    }
    std::unordered_set<std::uintptr_t> seen;
    for (std::uintptr_t g : globals) {
        for (const Page& p : pages(g))
            if (seen.insert(p.addr).second) out.push_back(p);
    }
    return out;
}

bool read_page(std::uintptr_t addr, Page& page, std::uintptr_t (&links)[4]) {
    std::uint8_t h[0x48]{};
    if (!plausible(addr) || !io().read_bytes(addr, h, sizeof(h))) return false;
    std::memcpy(&page.size, h + Offsets::LuauObject::page_size, 4);
    std::memcpy(&page.block, h + Offsets::LuauObject::page_block, 4);
    if (page.size < 0x1000 || page.size > 0x20000 || page.block < 16 || page.block > 1024 || (page.block & 7)) return false;
    std::memcpy(links, h, sizeof(links));
    page.addr = addr;
    return true;
}

std::vector<Page> pages(std::uintptr_t global) {
    std::vector<Page> out;
    std::unordered_set<std::uintptr_t> seen;
    std::vector<std::uintptr_t> todo;
    auto consider = [&](std::uintptr_t addr) {
        if (plausible(addr)) todo.push_back(addr);
    };
    std::uintptr_t head[0x100]{};
    if (io().read_bytes(global, head, sizeof(head))) {
        for (std::uintptr_t p : head) consider(p);
    }
    const std::uintptr_t roots[] = { Offsets::LuauGlobal::gcopages, Offsets::LuauGlobal::gcopages_large };
    for (std::uintptr_t root : roots) {
        std::uintptr_t p = 0;
        if (!io().read(global + root, p)) continue;
        std::unordered_set<std::uintptr_t> hops;
        for (int i = 0; i < 20000 && plausible(p); ++i) {
            if (!hops.insert(p).second) break;
            consider(p);
            std::uintptr_t next = 0;
            if (!io().read(p + Offsets::LuauGlobal::page_next_all, next) || next == p) break;
            p = next;
        }
    }
    while (!todo.empty()) {
        const std::uintptr_t addr = todo.back();
        todo.pop_back();
        Page page{};
        std::uintptr_t links[4]{};
        if (!seen.insert(addr).second || !read_page(addr, page, links)) continue;
        out.push_back(page);
        for (std::uintptr_t l : links)
            if (l) consider(l);
    }
    return out;
}

template <class F>
void each_block(const std::vector<Page>& list, F&& f) {
    std::vector<std::uint8_t> buf;
    for (const Page& page : list) {
        const std::size_t count = (page.size - Offsets::LuauObject::page_data) / page.block;
        buf.resize(count * page.block);
        if (!io().read_bytes(page.addr + Offsets::LuauObject::page_data, buf.data(), buf.size())) continue;
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint8_t* b = buf.data() + i * page.block;
            const std::uint8_t tt = b[Offsets::LuauObject::tt];
            if (tt < tt_string || tt > 11) continue;
            if (!f(page.addr + Offsets::LuauObject::page_data + i * page.block, b, page.block)) return;
        }
    }
}

bool table_from_block(const std::uint8_t* b, Table& t) {
    if (b[Offsets::LuauObject::tt] != tt_table) return false;
    t.lsz = b[Offsets::LuauObject::table_lsz];
    if (t.lsz == 0 || t.lsz > 18) return false;
    std::memcpy(&t.sizearray, b + Offsets::LuauObject::table_sizearray, 4);
    std::memcpy(&t.node, b + Offsets::LuauObject::table_node, 8);
    std::memcpy(&t.array, b + Offsets::LuauObject::table_array, 8);
    if (t.sizearray < 0 || t.sizearray > 1000000) return false;
    if (!t.node || (t.node & 7)) return false;
    if (t.node >= module() && t.node < module() + module_size()) return false;
    return true;
}

bool read_table(std::uintptr_t addr, Table& t) {
    std::uint8_t b[0x30]{};
    if (!plausible(addr) || !io().read_bytes(addr, b, sizeof(b))) return false;
    return table_from_block(b, t);
}

bool has_hash(const Table& t) {
    return plausible(t.node) && !(t.node >= module() && t.node < module() + module_size());
}

bool read_nodes(const Table& t, std::vector<std::uint8_t>& out) {
    out.clear();
    if (!has_hash(t)) return true;
    out.resize((std::size_t)Offsets::LuauObject::node_size << t.lsz);
    return io().read_bytes(t.node, out.data(), out.size());
}

bool read_tstring(std::uintptr_t ts, std::string& out) {
    std::uint32_t len = 0;
    if (!plausible(ts) || !io().read(ts + Offsets::LuauObject::string_len, len) || len > 0x10000) return false;
    out.resize(len);
    return len == 0 || io().read_bytes(ts + Offsets::LuauObject::string_data, out.data(), len);
}

std::uintptr_t u64(const std::uint8_t* b) {
    std::uintptr_t v = 0;
    std::memcpy(&v, b, 8);
    return v;
}

void new_func(lua_State* L, std::uintptr_t addr, bool proto);

void new_proxy(lua_State* L, std::uintptr_t addr) {
    lua_createtable(L, 0, 0);
    luaL_setmetatable(L, k_mt);
    lua_pushinteger(L, (lua_Integer)addr);
    lua_rawsetp(L, -2, &k_tag);
}

std::uintptr_t proxy_addr(lua_State* L, int idx) {
    lua_rawgetp(L, idx, &k_tag);
    const std::uintptr_t addr = (std::uintptr_t)lua_tointeger(L, -1);
    lua_pop(L, 1);
    return addr;
}

void push_tv_bytes(lua_State* L, const std::uint8_t* b) {
    std::int32_t tt = 0;
    std::memcpy(&tt, b + Offsets::LuauObject::tv_tt, 4);
    char text[48];
    switch (tt) {
    case tv_bool:
        lua_pushboolean(L, b[0] != 0);
        return;
    case tv_number: {
        double v = 0;
        std::memcpy(&v, b, 8);
        lua_pushnumber(L, v);
        return;
    }
    case tv_vector: {
        float v[3];
        std::memcpy(v, b, 8);
        std::memcpy(v + 2, b + 8, 4);
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, v[0]);
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, v[1]);
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, v[2]);
        lua_setfield(L, -2, "z");
        return;
    }
    case tv_string: {
        std::string s;
        if (read_tstring(u64(b), s)) lua_pushlstring(L, s.data(), s.size());
        else lua_pushnil(L);
        return;
    }
    case tv_table: {
        Table t{};
        if (read_table(u64(b), t)) new_proxy(L, u64(b));
        else lua_pushnil(L);
        return;
    }
    case tv_function:
        new_func(L, u64(b), false);
        return;
    case tv_userdata:
    case tv_thread:
        std::snprintf(text, sizeof(text), "%s: 0x%llX", tt == tv_thread ? "thread" : "userdata", (unsigned long long)u64(b));
        lua_pushstring(L, text);
        return;
    default:
        lua_pushnil(L);
        return;
    }
}

void push_tv(lua_State* L, std::uintptr_t tv) {
    std::uint8_t b[k_tv]{};
    if (!io().read_bytes(tv, b, sizeof(b))) lua_pushnil(L);
    else push_tv_bytes(L, b);
}

std::uintptr_t locate(lua_State* L, int idx, const Table& t) {
    if (lua_isinteger(L, idx)) {
        const lua_Integer k = lua_tointeger(L, idx);
        if (k >= 1 && k <= t.sizearray) return t.array + (std::uintptr_t)(k - 1) * k_tv;
    }
    if (lua_type(L, idx) != LUA_TSTRING) return 0;
    std::size_t len = 0;
    const char* key = lua_tolstring(L, idx, &len);
    std::vector<std::uint8_t> nodes;
    if (!read_nodes(t, nodes)) return 0;
    std::string text;
    for (std::size_t o = 0; o + Offsets::LuauObject::node_size <= nodes.size(); o += Offsets::LuauObject::node_size) {
        if ((nodes[o + Offsets::LuauObject::node_keytt] & 0xF) != tv_string) continue;
        const std::uintptr_t ts = u64(&nodes[o + Offsets::LuauObject::node_key]);
        if (!read_tstring(ts, text) || text.size() != len || std::memcmp(text.data(), key, len) != 0) continue;
        return t.node + o;
    }
    return 0;
}

int proxy_index(lua_State* L) {
    Table t{};
    if (!read_table(proxy_addr(L, 1), t)) {
        lua_pushnil(L);
        return 1;
    }
    const std::uintptr_t slot = locate(L, 2, t);
    if (slot) push_tv(L, slot);
    else lua_pushnil(L);
    return 1;
}

int proxy_newindex(lua_State* L) {
    Table t{};
    if (!read_table(proxy_addr(L, 1), t)) return luaL_error(L, "gc table is gone");
    const std::uintptr_t slot = locate(L, 2, t);
    if (!slot) return luaL_error(L, "gc table has no such field");
    std::int32_t tt = 0;
    if (!io().read(slot + Offsets::LuauObject::tv_tt, tt)) return luaL_error(L, "gc table read failed");
    if (tt == tv_number && lua_type(L, 3) == LUA_TNUMBER) {
        const double v = lua_tonumber(L, 3);
        io().write_bytes(slot, &v, sizeof(v));
    } else if (tt == tv_bool && lua_type(L, 3) == LUA_TBOOLEAN) {
        const std::uint32_t v = lua_toboolean(L, 3) ? 1u : 0u;
        io().write_bytes(slot, &v, sizeof(v));
    } else {
        return luaL_error(L, "gc table field is not a number or boolean of the same type");
    }
    return 0;
}

int proxy_len(lua_State* L) {
    Table t{};
    lua_pushinteger(L, read_table(proxy_addr(L, 1), t) ? t.sizearray : 0);
    return 1;
}

int proxy_tostring(lua_State* L) {
    char text[40];
    std::snprintf(text, sizeof(text), "gctable: 0x%llX", (unsigned long long)proxy_addr(L, 1));
    lua_pushstring(L, text);
    return 1;
}

int proxy_pairs(lua_State* L) {
    Table t{};
    const bool alive = read_table(proxy_addr(L, 1), t);
    lua_newtable(L);
    if (alive && t.sizearray > 0 && (std::size_t)t.sizearray <= k_array_max) {
        std::vector<std::uint8_t> arr((std::size_t)t.sizearray * k_tv);
        if (io().read_bytes(t.array, arr.data(), arr.size())) {
            for (std::int32_t i = 0; i < t.sizearray; ++i) {
                push_tv_bytes(L, arr.data() + (std::size_t)i * k_tv);
                if (lua_isnil(L, -1)) lua_pop(L, 1);
                else lua_rawseti(L, -2, (lua_Integer)i + 1);
            }
        }
    }
    std::vector<std::uint8_t> nodes;
    if (alive) read_nodes(t, nodes);
    std::string text;
    for (std::size_t o = 0; o + Offsets::LuauObject::node_size <= nodes.size(); o += Offsets::LuauObject::node_size) {
        const std::uint8_t kt = nodes[o + Offsets::LuauObject::node_keytt] & 0xF;
        const std::uint8_t* key = &nodes[o + Offsets::LuauObject::node_key];
        if (kt == tv_string && read_tstring(u64(key), text)) lua_pushlstring(L, text.data(), text.size());
        else if (kt == tv_number) {
            double v = 0;
            std::memcpy(&v, key, 8);
            lua_pushnumber(L, v);
        } else continue;
        push_tv_bytes(L, &nodes[o]);
        if (lua_isnil(L, -1)) lua_pop(L, 2);
        else lua_rawset(L, -3);
    }
    lua_getglobal(L, "next");
    lua_insert(L, -2);
    lua_pushnil(L);
    return 3;
}

int l_getgc(lua_State* L) {
    if (!luavm::open()) return luaL_error(L, "getgc: lua vm not found");
    const std::vector<Page> list = all_pages();
    if (list.empty()) return luaL_error(L, "getgc: lua vm not found");
    if (!lua_toboolean(L, 1)) {
        std::int64_t strings = 0, tables = 0, functions = 0, userdata = 0, threads = 0;
        each_block(list, [&](std::uintptr_t, const std::uint8_t* b, std::uint32_t) {
            switch (b[Offsets::LuauObject::tt]) {
            case tt_string: ++strings; break;
            case tt_table: ++tables; break;
            case 8: ++functions; break;
            case 9: ++userdata; break;
            case tt_thread: ++threads; break;
            default: break;
            }
            return true;
        });
        lua_createtable(L, 0, 6);
        lua_pushinteger(L, (lua_Integer)list.size());
        lua_setfield(L, -2, "pages");
        lua_pushinteger(L, strings);
        lua_setfield(L, -2, "strings");
        lua_pushinteger(L, tables);
        lua_setfield(L, -2, "tables");
        lua_pushinteger(L, functions);
        lua_setfield(L, -2, "functions");
        lua_pushinteger(L, userdata);
        lua_setfield(L, -2, "userdata");
        lua_pushinteger(L, threads);
        lua_setfield(L, -2, "threads");
        return 1;
    }
    const lua_Integer limit = luaL_optinteger(L, 2, 20000);
    lua_Integer n = 0;
    lua_createtable(L, 0, 0);
    each_block(list, [&](std::uintptr_t addr, const std::uint8_t* b, std::uint32_t block) {
        Table t{};
        if (block < 0x30 || !table_from_block(b, t)) return true;
        luaL_checkstack(L, 4, "getgc");
        new_proxy(L, addr);
        lua_rawseti(L, -2, ++n);
        return n < limit;
    });
    return 1;
}

bool item_from(lua_State* L, int key_idx, int value_idx, Item& item) {
    item.key = luaL_checkstring(L, key_idx);
    item.is_bool = false;
    item.num = 0;
    item.flag = false;
    if (lua_type(L, value_idx) == LUA_TNUMBER) {
        item.num = lua_tonumber(L, value_idx);
        return true;
    }
    if (lua_type(L, value_idx) == LUA_TBOOLEAN) {
        item.is_bool = true;
        item.flag = lua_toboolean(L, value_idx) != 0;
        return true;
    }
    return false;
}

int l_setgc(lua_State* L) {
    std::vector<Item> items;
    if (lua_istable(L, 1)) {
        lua_pushnil(L);
        while (lua_next(L, 1)) {
            Item item;
            if (lua_type(L, -2) != LUA_TSTRING || !item_from(L, -2, -1, item)) return luaL_error(L, "setgc: table entries must be name = number|boolean");
            items.push_back(item);
            lua_pop(L, 1);
        }
    } else {
        Item item;
        if (!item_from(L, 1, 2, item)) return luaL_error(L, "setgc: value must be a number or a boolean");
        items.push_back(item);
    }
    if (!luavm::open()) return luaL_error(L, "setgc: lua vm not found");
    const std::vector<Page> list = all_pages();
    if (list.empty()) return luaL_error(L, "setgc: lua vm not found");
    std::unordered_map<std::uintptr_t, std::size_t> keys;
    each_block(list, [&](std::uintptr_t addr, const std::uint8_t* b, std::uint32_t block) {
        if (b[Offsets::LuauObject::tt] != tt_string) return true;
        std::uint32_t len = 0;
        std::memcpy(&len, b + Offsets::LuauObject::string_len, 4);
        if (Offsets::LuauObject::string_data + len > block) return true;
        for (std::size_t i = 0; i < items.size(); ++i)
            if (items[i].key.size() == len && std::memcmp(b + Offsets::LuauObject::string_data, items[i].key.data(), len) == 0) keys[addr] = i;
        return true;
    });
    lua_Integer hits = 0;
    std::vector<std::uint8_t> nodes;
    each_block(list, [&](std::uintptr_t, const std::uint8_t* b, std::uint32_t block) {
        Table t{};
        if (block < 0x30 || !table_from_block(b, t) || !has_hash(t) || !read_nodes(t, nodes)) return true;
        for (std::size_t o = 0; o + Offsets::LuauObject::node_size <= nodes.size(); o += Offsets::LuauObject::node_size) {
            if ((nodes[o + Offsets::LuauObject::node_keytt] & 0xF) != tv_string) continue;
            const auto key = keys.find(u64(&nodes[o + Offsets::LuauObject::node_key]));
            if (key == keys.end()) continue;
            const Item& item = items[key->second];
            std::int32_t vtt = 0;
            std::memcpy(&vtt, &nodes[o + Offsets::LuauObject::tv_tt], 4);
            const int kind = vtt & 0xF;
            if (item.is_bool && kind == tv_bool) {
                const std::uint32_t v = item.flag ? 1u : 0u;
                if (io().write_bytes(t.node + o, &v, sizeof(v))) ++hits;
            } else if (!item.is_bool && kind == tv_number) {
                if (io().write_bytes(t.node + o, &item.num, sizeof(item.num))) ++hits;
            }
        }
        return true;
    });
    lua_pushinteger(L, hits);
    return 1;
}

bool same_tv(const std::uint8_t* node, lua_State* L, int idx) {
    std::int32_t tt = 0;
    std::memcpy(&tt, node + Offsets::LuauObject::tv_tt, 4);
    const int kind = lua_type(L, idx);
    if (kind == LUA_TNUMBER && tt == tv_number) {
        double v = 0;
        std::memcpy(&v, node, 8);
        return v == lua_tonumber(L, idx);
    }
    if (kind == LUA_TBOOLEAN && tt == tv_bool) return (node[0] != 0) == (lua_toboolean(L, idx) != 0);
    if (kind == LUA_TSTRING && tt == tv_string) {
        std::size_t len = 0;
        const char* want = lua_tolstring(L, idx, &len);
        std::string text;
        return read_tstring(u64(node), text) && text.size() == len && std::memcmp(text.data(), want, len) == 0;
    }
    return false;
}

int l_findgc(lua_State* L) {
    std::size_t klen = 0;
    const char* key = luaL_checklstring(L, 1, &klen);
    const bool filter = !lua_isnoneornil(L, 2);
    const lua_Integer limit = luaL_optinteger(L, 3, 100);
    if (!luavm::open()) return luaL_error(L, "findgc: lua vm not found");
    const std::vector<Page> list = all_pages();
    if (list.empty()) return luaL_error(L, "findgc: lua vm not found");
    std::unordered_set<std::uintptr_t> names;
    each_block(list, [&](std::uintptr_t addr, const std::uint8_t* b, std::uint32_t block) {
        if (b[Offsets::LuauObject::tt] != tt_string) return true;
        std::uint32_t len = 0;
        std::memcpy(&len, b + Offsets::LuauObject::string_len, 4);
        if (Offsets::LuauObject::string_data + len > block || len != klen) return true;
        if (std::memcmp(b + Offsets::LuauObject::string_data, key, klen) == 0) names.insert(addr);
        return true;
    });
    lua_createtable(L, 0, 0);
    if (names.empty() || limit < 1) return 1;
    lua_Integer n = 0;
    std::vector<std::uint8_t> nodes;
    each_block(list, [&](std::uintptr_t addr, const std::uint8_t* b, std::uint32_t block) {
        Table t{};
        if (block < 0x30 || !table_from_block(b, t) || !has_hash(t) || !read_nodes(t, nodes)) return true;
        for (std::size_t o = 0; o + Offsets::LuauObject::node_size <= nodes.size(); o += Offsets::LuauObject::node_size) {
            if ((nodes[o + Offsets::LuauObject::node_keytt] & 0xF) != tv_string) continue;
            if (!names.count(u64(&nodes[o + Offsets::LuauObject::node_key]))) continue;
            if (filter && !same_tv(&nodes[o], L, 2)) continue;
            luaL_checkstack(L, 6, "findgc");
            lua_createtable(L, 0, 2);
            push_tv_bytes(L, &nodes[o]);
            lua_setfield(L, -2, "value");
            new_proxy(L, addr);
            lua_setfield(L, -2, "table");
            lua_rawseti(L, -2, ++n);
            return n < limit;
        }
        return true;
    });
    return 1;
}

void new_func(lua_State* L, std::uintptr_t addr, bool proto) {
    lua_createtable(L, 0, 0);
    luaL_setmetatable(L, k_fn);
    lua_pushinteger(L, (lua_Integer)addr);
    lua_rawsetp(L, -2, &k_fn_tag);
    lua_pushboolean(L, proto);
    lua_rawsetp(L, -2, &k_proto_tag);
}

bool func_addr(lua_State* L, int idx, std::uintptr_t& addr, bool& proto) {
    if (!lua_istable(L, idx) || !lua_getmetatable(L, idx)) return false;
    luaL_getmetatable(L, k_fn);
    const bool ok = lua_rawequal(L, -1, -2) != 0;
    lua_pop(L, 2);
    if (!ok) return false;
    lua_rawgetp(L, idx, &k_fn_tag);
    addr = (std::uintptr_t)lua_tointeger(L, -1);
    lua_pop(L, 1);
    lua_rawgetp(L, idx, &k_proto_tag);
    proto = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return addr != 0;
}

std::uintptr_t proto_of(std::uintptr_t fn, bool as_proto, std::uint8_t& nups, bool& is_c) {
    is_c = false;
    nups = 0;
    if (as_proto) return fn;
    std::uint8_t flag = 0;
    io().read(fn + 3, flag);
    io().read(fn + 4, nups);
    is_c = flag != 0;
    if (is_c) return 0;
    std::uintptr_t p = 0;
    io().read(fn + 0x18, p);
    return p;
}

std::string decode_ptr(std::uintptr_t, std::uintptr_t field, bool sub) {
    std::uint64_t stored = 0;
    if (!io().read(field, stored)) return {};
    std::string text;
    const std::uintptr_t decoded = sub ? (std::uintptr_t)(stored - field) : (std::uintptr_t)(stored ^ field);
    if (read_tstring(decoded, text)) return text;
    if (read_tstring((std::uintptr_t)stored, text)) return text;
    return {};
}

std::uintptr_t upvalue_slot(std::uintptr_t fn, bool is_c, int index, std::uint8_t nups) {
    if (index < 1 || index > nups) return 0;
    return fn + (is_c ? 0x30 : 0x20) + (std::uintptr_t)(index - 1) * k_tv;
}

int l_getupvalues(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "getupvalues expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    proto_of(addr, proto, nups, is_c);
    lua_createtable(L, nups, 0);
    if (proto) return 1;
    for (int i = 1; i <= nups; ++i) {
        push_tv(L, upvalue_slot(addr, is_c, i, nups));
        lua_rawseti(L, -2, i);
    }
    return 1;
}

int l_getupvalue(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "getupvalue expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    proto_of(addr, proto, nups, is_c);
    const std::uintptr_t slot = upvalue_slot(addr, is_c, (int)luaL_checkinteger(L, 2), nups);
    if (!slot) lua_pushnil(L);
    else push_tv(L, slot);
    return 1;
}

int l_setupvalue(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto) || proto) return luaL_error(L, "setupvalue expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    proto_of(addr, proto, nups, is_c);
    const std::uintptr_t slot = upvalue_slot(addr, is_c, (int)luaL_checkinteger(L, 2), nups);
    if (!slot) return luaL_error(L, "setupvalue: bad index");
    std::int32_t tt = 0;
    io().read(slot + Offsets::LuauObject::tv_tt, tt);
    if (tt == tv_number && lua_type(L, 3) == LUA_TNUMBER) {
        const double v = lua_tonumber(L, 3);
        io().write_bytes(slot, &v, sizeof(v));
    } else if (tt == tv_bool && lua_type(L, 3) == LUA_TBOOLEAN) {
        const std::uint32_t v = lua_toboolean(L, 3) ? 1u : 0u;
        io().write_bytes(slot, &v, sizeof(v));
    } else return luaL_error(L, "setupvalue: number or boolean of the same type");
    lua_pushboolean(L, 1);
    return 1;
}

std::uintptr_t constant_slot(std::uintptr_t proto, int index, int& count) {
    std::int32_t n = 0;
    std::uintptr_t k = 0;
    io().read(proto + 0xb0, n);
    io().read(proto + 0x80, k);
    count = n;
    if (index < 1 || index > n || !plausible(k)) return 0;
    return k + (std::uintptr_t)(index - 1) * k_tv;
}

int l_getconstants(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "getconstants expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    const std::uintptr_t p = proto_of(addr, proto, nups, is_c);
    lua_newtable(L);
    if (!p) return 1;
    int count = 0;
    constant_slot(p, 1, count);
    for (int i = 1; i <= count && i <= 4096; ++i) {
        const std::uintptr_t slot = constant_slot(p, i, count);
        if (slot) push_tv(L, slot);
        else lua_pushnil(L);
        lua_rawseti(L, -2, i);
    }
    return 1;
}

int l_getconstant(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "getconstant expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    const std::uintptr_t p = proto_of(addr, proto, nups, is_c);
    int count = 0;
    const std::uintptr_t slot = p ? constant_slot(p, (int)luaL_checkinteger(L, 2), count) : 0;
    if (!slot) lua_pushnil(L);
    else push_tv(L, slot);
    return 1;
}

int l_setconstant(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "setconstant expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    const std::uintptr_t p = proto_of(addr, proto, nups, is_c);
    int count = 0;
    const std::uintptr_t slot = p ? constant_slot(p, (int)luaL_checkinteger(L, 2), count) : 0;
    if (!slot) return luaL_error(L, "setconstant: bad index");
    std::int32_t tt = 0;
    io().read(slot + Offsets::LuauObject::tv_tt, tt);
    if (tt == tv_number && lua_type(L, 3) == LUA_TNUMBER) {
        const double v = lua_tonumber(L, 3);
        io().write_bytes(slot, &v, sizeof(v));
    } else if (tt == tv_bool && lua_type(L, 3) == LUA_TBOOLEAN) {
        const std::uint32_t v = lua_toboolean(L, 3) ? 1u : 0u;
        io().write_bytes(slot, &v, sizeof(v));
    } else return luaL_error(L, "setconstant: number or boolean of the same type");
    lua_pushboolean(L, 1);
    return 1;
}

int l_getprotos(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "getprotos expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    const std::uintptr_t p = proto_of(addr, proto, nups, is_c);
    lua_newtable(L);
    if (!p) return 1;
    std::int32_t n = 0;
    std::uintptr_t arr = 0;
    io().read(p + 0xac, n);
    io().read(p + 0x58, arr);
    if (n < 0 || n > 256 || !plausible(arr)) return 1;
    for (int i = 0; i < n; ++i) {
        std::uintptr_t child = 0;
        io().read(arr + (std::uintptr_t)i * 8, child);
        if (!plausible(child)) lua_pushnil(L);
        else new_func(L, child, true);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int l_getinfo(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "getinfo expects a gc function");
    std::uint8_t nups = 0;
    bool is_c = false;
    const std::uintptr_t p = proto_of(addr, proto, nups, is_c);
    lua_createtable(L, 0, 6);
    lua_pushboolean(L, is_c);
    lua_setfield(L, -2, "is_c");
    lua_pushinteger(L, nups);
    lua_setfield(L, -2, "nups");
    if (!p) return 1;
    std::uint8_t params = 0;
    std::uint8_t pnups = 0;
    std::int32_t line = 0;
    io().read(p + 3, pnups);
    io().read(p + 4, params);
    io().read(p + 0x14, line);
    const std::string source = decode_ptr(p, p + 0x30, true);
    const std::string name = decode_ptr(p, p + 0x20, false);
    lua_pushinteger(L, pnups);
    lua_setfield(L, -2, "nups");
    lua_pushinteger(L, params);
    lua_setfield(L, -2, "numparams");
    lua_pushinteger(L, line);
    lua_setfield(L, -2, "linedefined");
    lua_pushlstring(L, source.data(), source.size());
    lua_setfield(L, -2, "source");
    lua_pushlstring(L, name.data(), name.size());
    lua_setfield(L, -2, "name");
    return 1;
}

void collect_scripts(std::vector<std::uint64_t>& out) {
    const std::uint64_t dm = datamodel();
    if (!dm) return;
    std::vector<std::uint64_t> st;
    st.push_back(dm);
    while (!st.empty() && out.size() < 4000) {
        const std::uint64_t cur = st.back();
        st.pop_back();
        std::string cls;
        game::read_class(cur, cls);
        if (cls == "Script" || cls == "LocalScript" || cls == "ModuleScript") out.push_back(cur);
        std::vector<std::uint64_t> kids;
        if (game::children(cur, kids)) st.insert(st.end(), kids.begin(), kids.end());
    }
}

int scripts_matching(lua_State* L, const char* only) {
    if (!luavm::open()) return luaL_error(L, "getscripts: lua vm not found");
    std::vector<std::uint64_t> insts;
    collect_scripts(insts);
    std::vector<std::string> sources;
    const std::vector<Page> list = all_pages();
    int seen = 0;
    each_block(list, [&](std::uintptr_t addr, const std::uint8_t* b, std::uint32_t block) {
        if (b[Offsets::LuauObject::tt] != tv_function || block < 0x20 || seen++ > 4000) return seen <= 4000;
        std::uint8_t nups = 0;
        bool is_c = false;
        const std::uintptr_t p = proto_of(addr, false, nups, is_c);
        if (!p) return true;
        const std::string source = decode_ptr(p, p + 0x30, true);
        if (!source.empty()) sources.push_back(source);
        return true;
    });
    lua_newtable(L);
    int n = 0;
    for (std::uint64_t inst : insts) {
        std::string cls;
        std::string name;
        game::read_class(inst, cls);
        if (only && cls != only) continue;
        game::read_name(inst, name);
        bool hit = sources.empty();
        for (const std::string& source : sources)
            if (!name.empty() && source.find(name) != std::string::npos) { hit = true; break; }
        if (!hit) continue;
        game::push_instance(L, inst);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int l_getscripts(lua_State* L) { return scripts_matching(L, nullptr); }
int l_getmodules(lua_State* L) { return scripts_matching(L, "ModuleScript"); }

int fn_tostring(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    func_addr(L, 1, addr, proto);
    char text[64];
    std::snprintf(text, sizeof(text), "%s: 0x%llX", proto ? "proto" : "function", (unsigned long long)addr);
    lua_pushstring(L, text);
    return 1;
}

std::unordered_map<std::uintptr_t, std::uintptr_t> g_saved_proto;
char k_hook;

int fn_call(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return luaL_error(L, "cannot call a game closure");
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &k_hook) == LUA_TTABLE) {
        lua_rawgetp(L, -1, (void*)addr);
        if (lua_isfunction(L, -1)) {
            lua_remove(L, -2);
            lua_insert(L, 1);
            lua_remove(L, 2);
            const int n = lua_gettop(L) - 1;
            lua_call(L, n, LUA_MULTRET);
            return lua_gettop(L);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return luaL_error(L, "cannot call a game closure");
}

bool hook_gc(lua_State* L) {
    std::uintptr_t dst = 0;
    bool dst_proto = false;
    if (!func_addr(L, 1, dst, dst_proto) || dst_proto) return false;
    std::uintptr_t src = 0;
    bool src_proto = false;
    if (func_addr(L, 2, src, src_proto) && !src_proto) {
        std::uint8_t dc = 0;
        std::uint8_t sc = 0;
        std::uint8_t dn = 0;
        std::uint8_t sn = 0;
        io().read(dst + 3, dc);
        io().read(src + 3, sc);
        io().read(dst + 4, dn);
        io().read(src + 4, sn);
        if (dc || sc) return luaL_error(L, "hookfunction: C closure") != 0;
        if (sn > dn) return luaL_error(L, "hookfunction hook has more upvalues than the target") != 0;
        std::uintptr_t oldp = 0;
        std::uintptr_t newp = 0;
        if (!io().read(dst + 0x18, oldp) || !io().read(src + 0x18, newp) || !plausible(newp)) return luaL_error(L, "hookfunction: no proto") != 0;
        if (!g_saved_proto.count(dst)) g_saved_proto[dst] = oldp;
        if (!io().write_bytes(dst + 0x18, &newp, sizeof(newp))) return luaL_error(L, "hookfunction: write failed") != 0;
        lua_pushvalue(L, 1);
        return true;
    }
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &k_hook) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &k_hook);
    }
    lua_pushvalue(L, 2);
    lua_rawsetp(L, -2, (void*)dst);
    lua_pop(L, 1);
    lua_pushvalue(L, 1);
    return true;
}

bool unhook_gc(lua_State* L) {
    std::uintptr_t addr = 0;
    bool proto = false;
    if (!func_addr(L, 1, addr, proto)) return false;
    const auto it = g_saved_proto.find(addr);
    if (it != g_saved_proto.end()) {
        io().write_bytes(addr + 0x18, &it->second, sizeof(it->second));
        g_saved_proto.erase(it);
    }
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &k_hook) == LUA_TTABLE) {
        lua_pushnil(L);
        lua_rawsetp(L, -2, (void*)addr);
    }
    lua_pop(L, 1);
    lua_pushboolean(L, 1);
    return true;
}
} // namespace

void open(lua_State* L) {
    luaL_newmetatable(L, k_mt);
    lua_pushcfunction(L, proxy_index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, proxy_newindex);
    lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, proxy_len);
    lua_setfield(L, -2, "__len");
    lua_pushcfunction(L, proxy_pairs);
    lua_setfield(L, -2, "__pairs");
    lua_pushcfunction(L, proxy_tostring);
    lua_setfield(L, -2, "__tostring");
    lua_pop(L, 1);
    lua_pushcfunction(L, l_getgc);
    lua_setglobal(L, "getgc");
    lua_pushcfunction(L, l_setgc);
    lua_setglobal(L, "setgc");
    lua_pushcfunction(L, l_findgc);
    lua_setglobal(L, "findgc");
    luaL_newmetatable(L, k_fn);
    lua_pushcfunction(L, fn_tostring);
    lua_setfield(L, -2, "__tostring");
    lua_pushcfunction(L, fn_call);
    lua_setfield(L, -2, "__call");
    lua_pop(L, 1);
    lua_pushcfunction(L, l_getupvalues);
    lua_setglobal(L, "getupvalues");
    lua_pushcfunction(L, l_getupvalue);
    lua_setglobal(L, "getupvalue");
    lua_pushcfunction(L, l_setupvalue);
    lua_setglobal(L, "setupvalue");
    lua_pushcfunction(L, l_getconstants);
    lua_setglobal(L, "getconstants");
    lua_pushcfunction(L, l_getconstant);
    lua_setglobal(L, "getconstant");
    lua_pushcfunction(L, l_setconstant);
    lua_setglobal(L, "setconstant");
    lua_pushcfunction(L, l_getprotos);
    lua_setglobal(L, "getprotos");
    lua_pushcfunction(L, l_getinfo);
    lua_setglobal(L, "getinfo");
    lua_pushcfunction(L, l_getscripts);
    lua_setglobal(L, "getscripts");
    lua_pushcfunction(L, l_getmodules);
    lua_setglobal(L, "getloadedmodules");
}

bool hookfunction(lua_State* L) { return hook_gc(L); }
bool unhook(lua_State* L) { return unhook_gc(L); }
} // namespace cheat::luavm::gc
