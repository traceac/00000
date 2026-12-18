#include "enum_desc.h"
#include "../../core/link.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstring>
#include <string>
#include <vector>

namespace cheat::luavm::game::enum_desc {
namespace {
constexpr const char* k_item = "cheat.EnumItem";
constexpr const char* k_type = "cheat.Enum";

struct Item {
    std::string name;
    int value = 0;
};

struct EnumRec {
    std::uintptr_t desc = 0;
    std::string name;
    std::vector<Item> items;
};

std::vector<EnumRec> g_enum;
bool g_ready = false;

struct ItemUd {
    int ei;
    int ii;
};

std::uint64_t at(const std::uint8_t* b) {
    std::uint64_t v = 0;
    std::memcpy(&v, b, 8);
    return v;
}

bool in_image(std::uintptr_t p) { return p >= module() && p < module() + module_size(); }

const std::string& rtti(std::uintptr_t vt, std::vector<std::string>& cache, std::uintptr_t rlo) {
    const std::size_t i = (vt - rlo) / 8;
    if (i < cache.size() && !cache[i].empty()) return cache[i];
    static const std::string empty;
    if (i >= cache.size()) return empty;
    std::string& s = cache[i];
    std::uintptr_t col = 0;
    std::uint32_t td = 0;
    char text[240]{};
    if (io().read(vt - 8, col) && plausible(col) && io().read(col + 0xC, td) && io().read_bytes(module() + td + 0x10, text, sizeof(text) - 1)) s = text;
    else s = " ";
    return s;
}

bool load() {
    if (g_ready) return !g_enum.empty();
    if (!cheat::luavm::open()) return false;
    g_ready = true;
    std::uintptr_t data_va = 0;
    std::size_t data_size = 0;
    std::uintptr_t rlo = 0;
    std::size_t rsize = 0;
    if (!section(".data", data_va, data_size) || !section(".rdata", rlo, rsize)) return false;
    std::vector<std::uint8_t> data(data_size);
    constexpr std::size_t step = 0x10000;
    for (std::size_t o = 0; o < data.size(); o += step) {
        const std::size_t n = data.size() - o < step ? data.size() - o : step;
        if (!io().read_bytes(data_va + o, data.data() + o, n)) std::memset(data.data() + o, 0, n);
    }
    std::vector<std::string> types(rsize / 8);
    for (std::size_t i = 0; i + 0x50 <= data.size(); i += 8) {
        const std::uintptr_t vt = (std::uintptr_t)at(data.data() + i);
        if (vt < rlo || vt >= rlo + rsize || (vt & 7)) continue;
        const std::uint64_t count = at(data.data() + i + 0x48);
        const std::uintptr_t items = (std::uintptr_t)at(data.data() + i + 0x40);
        if (count < 1 || count > 512 || !in_image(items)) continue;
        const std::uintptr_t label = (std::uintptr_t)at(data.data() + i + 8);
        std::string name;
        if (!plausible(label) || in_image(label) || !read_string(label, name) || name.empty()) continue;
        const std::string& kind = rtti(vt, types, rlo);
        if (kind.find("EnumDesc@") == std::string::npos) continue;
        std::vector<std::uint8_t> raw((std::size_t)count * 0x38);
        if (!io().read_bytes(items, raw.data(), raw.size())) continue;
        EnumRec rec;
        rec.desc = data_va + i;
        rec.name = name;
        rec.items.reserve((std::size_t)count);
        for (std::uint64_t n = 0; n < count; ++n) {
            const std::uint8_t* row = raw.data() + (std::size_t)n * 0x38;
            const std::uintptr_t iname = (std::uintptr_t)at(row + 8);
            std::string text;
            if (!plausible(iname) || !read_string(iname, text) || text.empty()) continue;
            std::int32_t value = 0;
            std::memcpy(&value, row + 0x30, 4);
            rec.items.push_back({ std::move(text), value });
        }
        if (!rec.items.empty()) g_enum.push_back(std::move(rec));
    }
    return !g_enum.empty();
}

ItemUd* test_item(lua_State* L, int idx) { return static_cast<ItemUd*>(luaL_testudata(L, idx, k_item)); }

int ei_of(lua_State* L, int idx) {
    lua_getfield(L, idx, "\1");
    const int ei = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    return ei;
}

void push_item(lua_State* L, int ei, int ii) {
    ItemUd* u = static_cast<ItemUd*>(lua_newuserdatauv(L, sizeof(ItemUd), 0));
    u->ei = ei;
    u->ii = ii;
    luaL_setmetatable(L, k_item);
}

int item_index(lua_State* L) {
    const ItemUd* u = static_cast<ItemUd*>(luaL_checkudata(L, 1, k_item));
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Name")) lua_pushlstring(L, g_enum[(std::size_t)u->ei].items[(std::size_t)u->ii].name.data(), g_enum[(std::size_t)u->ei].items[(std::size_t)u->ii].name.size());
    else if (!std::strcmp(key, "Value")) lua_pushinteger(L, g_enum[(std::size_t)u->ei].items[(std::size_t)u->ii].value);
    else if (!std::strcmp(key, "EnumType")) {
        lua_getglobal(L, "Enum");
        lua_getfield(L, -1, g_enum[(std::size_t)u->ei].name.c_str());
        lua_remove(L, -2);
    } else lua_pushnil(L);
    return 1;
}

int item_eq(lua_State* L) {
    const ItemUd* a = test_item(L, 1);
    const ItemUd* b = test_item(L, 2);
    lua_pushboolean(L, a && b && a->ei == b->ei && g_enum[(std::size_t)a->ei].items[(std::size_t)a->ii].value == g_enum[(std::size_t)b->ei].items[(std::size_t)b->ii].value);
    return 1;
}

int item_tostring(lua_State* L) {
    const ItemUd* u = static_cast<ItemUd*>(luaL_checkudata(L, 1, k_item));
    const EnumRec& e = g_enum[(std::size_t)u->ei];
    const std::string text = "Enum." + e.name + "." + e.items[(std::size_t)u->ii].name;
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int type_tostring(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    const int ei = ei_of(L, 1);
    if (ei < 0 || ei >= (int)g_enum.size()) {
        lua_pushstring(L, "Enum");
        return 1;
    }
    const std::string text = "Enum." + g_enum[(std::size_t)ei].name;
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int type_index(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    const char* key = luaL_checkstring(L, 2);
    lua_pushvalue(L, 2);
    lua_rawget(L, 1);
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 1);
    const int ei = ei_of(L, 1);
    if (ei < 0 || ei >= (int)g_enum.size()) { lua_pushnil(L); return 1; }
    if (!std::strcmp(key, "GetEnumItems")) { lua_pushcfunction(L, [](lua_State* L) {
        luaL_checktype(L, 1, LUA_TTABLE);
        const int ei = ei_of(L, 1);
        lua_createtable(L, (int)g_enum[(std::size_t)ei].items.size(), 0);
        for (int i = 0; i < (int)g_enum[(std::size_t)ei].items.size(); ++i) {
            push_item(L, ei, i);
            lua_rawseti(L, -2, i + 1);
        }
        return 1;
    }); return 1; }
    if (!std::strcmp(key, "FromName")) { lua_pushcfunction(L, [](lua_State* L) {
        luaL_checktype(L, 1, LUA_TTABLE);
        const int ei = ei_of(L, 1);
        const char* name = luaL_checkstring(L, 2);
        const EnumRec& e = g_enum[(std::size_t)ei];
        for (int i = 0; i < (int)e.items.size(); ++i)
            if (e.items[(std::size_t)i].name == name) { push_item(L, ei, i); return 1; }
        lua_pushnil(L);
        return 1;
    }); return 1; }
    if (!std::strcmp(key, "FromValue")) { lua_pushcfunction(L, [](lua_State* L) {
        luaL_checktype(L, 1, LUA_TTABLE);
        const int ei = ei_of(L, 1);
        const int value = (int)luaL_checkinteger(L, 2);
        const EnumRec& e = g_enum[(std::size_t)ei];
        for (int i = 0; i < (int)e.items.size(); ++i)
            if (e.items[(std::size_t)i].value == value) { push_item(L, ei, i); return 1; }
        lua_pushnil(L);
        return 1;
    }); return 1; }
    lua_pushnil(L);
    return 1;
}

int enum_index(lua_State* L) {
    const char* key = luaL_checkstring(L, 2);
    lua_pushvalue(L, 2);
    lua_rawget(L, 1);
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 1);
    if (!std::strcmp(key, "GetEnums")) {
        lua_pushcfunction(L, [](lua_State* L) {
            lua_createtable(L, (int)g_enum.size(), 0);
            lua_getglobal(L, "Enum");
            for (int i = 0; i < (int)g_enum.size(); ++i) {
                lua_getfield(L, -1, g_enum[(std::size_t)i].name.c_str());
                lua_rawseti(L, -3, i + 1);
            }
            lua_pop(L, 1);
            return 1;
        });
        return 1;
    }
    lua_pushnil(L);
    return 1;
}
} // namespace

bool open(lua_State* L) {
    if (!load()) return false;
    if (luaL_newmetatable(L, k_item)) {
        lua_pushcfunction(L, item_index);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, item_eq);
        lua_setfield(L, -2, "__eq");
        lua_pushcfunction(L, item_tostring);
        lua_setfield(L, -2, "__tostring");
    }
    lua_pop(L, 1);
    if (luaL_newmetatable(L, k_type)) {
        lua_pushcfunction(L, type_index);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, type_tostring);
        lua_setfield(L, -2, "__tostring");
    }
    lua_pop(L, 1);
    lua_getglobal(L, "Enum");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_createtable(L, 0, (int)g_enum.size());
        lua_pushvalue(L, -1);
        lua_setglobal(L, "Enum");
    }
    if (luaL_newmetatable(L, "cheat.EnumRoot")) {
        lua_pushcfunction(L, enum_index);
        lua_setfield(L, -2, "__index");
    }
    lua_setmetatable(L, -2);
    for (int ei = 0; ei < (int)g_enum.size(); ++ei) {
        const EnumRec& e = g_enum[(std::size_t)ei];
        lua_createtable(L, 0, (int)e.items.size() + 1);
        luaL_setmetatable(L, k_type);
        lua_pushinteger(L, ei);
        lua_setfield(L, -2, "\1");
        for (int ii = 0; ii < (int)e.items.size(); ++ii) {
            push_item(L, ei, ii);
            lua_setfield(L, -2, e.items[(std::size_t)ii].name.c_str());
        }
        lua_setfield(L, -2, e.name.c_str());
    }
    lua_pop(L, 1);
    return true;
}

bool push_value(lua_State* L, std::uintptr_t desc, int value) {
    for (int ei = 0; ei < (int)g_enum.size(); ++ei) {
        if (g_enum[(std::size_t)ei].desc != desc) continue;
        const EnumRec& e = g_enum[(std::size_t)ei];
        for (int ii = 0; ii < (int)e.items.size(); ++ii)
            if (e.items[(std::size_t)ii].value == value) { push_item(L, ei, ii); return true; }
        lua_pushinteger(L, value);
        return true;
    }
    return false;
}

bool read_value(lua_State* L, int idx, int& value) {
    const ItemUd* u = test_item(L, idx);
    if (!u) return false;
    value = g_enum[(std::size_t)u->ei].items[(std::size_t)u->ii].value;
    return true;
}

const char* name_of(lua_State* L, int idx) {
    const ItemUd* u = test_item(L, idx);
    if (!u) return nullptr;
    return g_enum[(std::size_t)u->ei].items[(std::size_t)u->ii].name.c_str();
}
} // namespace cheat::luavm::game::enum_desc
