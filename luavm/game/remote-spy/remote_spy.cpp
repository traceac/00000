#include "remote_spy.h"
#include "../instance.h"
#include "../object.h"
#include "../vector.h"
#include "../variant/variant.h"
#include "../../core/link.h"
#include "../../gate/call_gate.h"
#include "../../gate/find-dll-cave/find_dll_cave.h"
#include "../../gate/mark-cfg/mark_cfg.h"
#include "../../gate/write-protected/write_protected.h"
#include "../../reflect/reflect.h"
#include "../../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <windows.h>

#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cheat::luavm::game::spy {
namespace {
struct Slot {
    std::uintptr_t at = 0;
    std::uintptr_t orig = 0;
    std::uintptr_t stub = 0;
};

struct Row {
    bool incoming = false;
    std::string path;
    std::string args;
};

std::mutex g_mu;
std::deque<Row> g_rows;
std::vector<Slot> g_slots;
std::uintptr_t g_ring = 0;
std::thread g_thread;
std::atomic<bool> g_stop{ true };
std::atomic<bool> g_on{ false };
constexpr int k_cap = 256;
constexpr int k_stride = 0x20;

std::string path_of(std::uint64_t inst) {
    std::string path;
    for (int i = 0; inst && i < 64; ++i) {
        std::string name;
        read_name(inst, name);
        path = path.empty() ? name : name + "." + path;
        inst = parent_of(inst);
    }
    return path;
}

void push_row(bool incoming, const std::string& path, const std::string& args) {
    std::lock_guard<std::mutex> lock(g_mu);
    g_rows.push_back({ incoming, path, args });
    if (g_rows.size() > 400) g_rows.pop_front();
}

std::string quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '\\' || c == '"') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string from_lua(lua_State* L, int i) {
    std::uint64_t inst = 0;
    float v[3]{};
    const int t = lua_type(L, i);
    if (t == LUA_TBOOLEAN) return lua_toboolean(L, i) ? "true" : "false";
    if (t == LUA_TNUMBER) return lua_tostring(L, i);
    if (t == LUA_TSTRING) return quote(lua_tostring(L, i));
    if (read_instance(L, i, inst)) return path_of(inst);
    if (read_vector(L, i, v)) return "Vector3.new(" + std::to_string(v[0]) + ", " + std::to_string(v[1]) + ", " + std::to_string(v[2]) + ")";
    std::size_t len = 0;
    const char* s = luaL_tolstring(L, i, &len);
    std::string text(s, len);
    lua_pop(L, 1);
    return text;
}

int on_event(lua_State* L) {
    if (!g_on.load()) return 0;
    const auto inst = (std::uint64_t)lua_tointeger(L, lua_upvalueindex(1));
    std::string args;
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        if (i > 1) args += ", ";
        args += from_lua(L, i);
    }
    push_row(true, path_of(inst), args);
    return 0;
}

int on_added(lua_State* L) {
    if (!g_on.load()) return 0;
    std::uint64_t inst = 0;
    if (!read_instance(L, 1, inst)) return 0;
    std::string cls;
    if (!read_class(inst, cls) || (cls != "RemoteEvent" && cls != "UnreliableRemoteEvent")) return 0;
    lua_pushvalue(L, 1);
    lua_getfield(L, -1, "OnClientEvent");
    if (!lua_isuserdata(L, -1)) {
        lua_pop(L, 2);
        return 0;
    }
    lua_getfield(L, -1, "Connect");
    lua_pushvalue(L, -2);
    lua_pushinteger(L, (lua_Integer)inst);
    lua_pushcclosure(L, on_event, 1);
    if (lua_pcall(L, 2, 0, 0) != LUA_OK) lua_pop(L, 1);
    lua_pop(L, 2);
    return 0;
}

void watch_tree(lua_State* L, std::uint64_t inst, int depth) {
    if (depth > 16) return;
    std::string cls;
    read_class(inst, cls);
    if (cls == "RemoteEvent" || cls == "UnreliableRemoteEvent") {
        push_instance(L, inst);
        on_added(L);
        lua_pop(L, 1);
    }
    std::vector<std::uint64_t> kids;
    if (!children(inst, kids)) return;
    for (std::uint64_t k : kids) watch_tree(L, k, depth + 1);
}

std::string from_value(const variant::Value& v) {
    if (v.kind == variant::Value::Kind::boolean) return v.flag ? "true" : "false";
    if (v.kind == variant::Value::Kind::number) return std::to_string(v.number);
    if (v.kind == variant::Value::Kind::text) return quote(v.text);
    if (v.kind == variant::Value::Kind::instance) return path_of(v.inst);
    if (v.kind == variant::Value::Kind::vector3) return "Vector3.new(" + std::to_string(v.f[0]) + ", " + std::to_string(v.f[1]) + ", " + std::to_string(v.f[2]) + ")";
    if (v.kind == variant::Value::Kind::nil) return "nil";
    return "nil";
}

void emit(std::uint8_t*& p, std::initializer_list<std::uint8_t> b) {
    for (std::uint8_t x : b) *p++ = x;
}

void emit64(std::uint8_t*& p, std::uint64_t v) {
    std::memcpy(p, &v, 8);
    p += 8;
}

std::vector<std::uint8_t> stub_for(std::uintptr_t ring, std::uintptr_t orig) {
    std::uint8_t raw[128]{};
    std::uint8_t* p = raw;
    emit(p, { 0x53, 0x56, 0x48, 0x89, 0xCB, 0x48, 0x89, 0xD6, 0x48, 0x8B, 0x46, 0x08, 0x48, 0x85, 0xC0, 0x74, 0x04, 0xF0, 0xFF, 0x40, 0x08 });
    emit(p, { 0x49, 0xBA });
    emit64(p, ring);
    emit(p, { 0xB8, 0x01, 0x00, 0x00, 0x00, 0xF0, 0x41, 0x0F, 0xC1, 0x02, 0x25, 0xFF, 0x00, 0x00, 0x00, 0x6B, 0xC0, 0x20, 0x4D, 0x8D, 0x5C, 0x02, 0x20 });
    emit(p, { 0x49, 0x89, 0x1B, 0x48, 0x8B, 0x06, 0x49, 0x89, 0x43, 0x08, 0x48, 0x8B, 0x46, 0x08, 0x49, 0x89, 0x43, 0x10, 0x41, 0xC7, 0x43, 0x18, 0x01, 0x00, 0x00, 0x00, 0x5E, 0x5B });
    emit(p, { 0x49, 0xBA });
    emit64(p, orig);
    emit(p, { 0x41, 0xFF, 0xE2 });
    return std::vector<std::uint8_t>(raw, p);
}

bool hook_name(const char* name) {
    std::vector<std::uintptr_t> slots;
    reflect::bound_slots_all(name, slots);
    for (std::uintptr_t slot : slots) {
        std::uintptr_t fn = 0;
        if (!io().read(slot, fn) || !fn) continue;
        bool seen = false;
        for (const Slot& s : g_slots)
            if (s.at == slot) seen = true;
        if (seen) continue;
        std::uintptr_t orig = fn;
        std::uint8_t sig[2]{};
        if (io().read_bytes(fn, sig, 2) && sig[0] == 0x53 && sig[1] == 0x56) {
            std::uint8_t body[96]{};
            if (io().read_bytes(fn, body, sizeof(body))) {
                for (int i = 0; i + 10 < (int)sizeof(body); ++i) {
                    if (body[i] == 0x49 && body[i + 1] == 0xBA && body[i + 10] == 0x41 && body[i + 11] == 0xFF && body[i + 12] == 0xE2) {
                        std::memcpy(&orig, body + i + 2, 8);
                        break;
                    }
                }
            }
        }
        const std::vector<std::uint8_t> code = stub_for(g_ring, orig);
        const std::uintptr_t cave = gate::find_dll_cave(code.size());
        if (!cave || !gate::write_protected(cave, code.data(), code.size())) continue;
        FlushInstructionCache(io().handle(), (void*)cave, code.size());
        gate::mark_cfg(cave);
        if (!gate::write_protected(slot, &cave, sizeof(cave))) continue;
        g_slots.push_back({ slot, orig, cave });
    }
    return !g_slots.empty();
}

void drain() {
    if (!g_ring) return;
    static std::uint32_t tail = 0;
    std::uint32_t w = 0;
    if (!io().read(g_ring, w)) return;
    int budget = 32;
    while (tail != w && budget-- > 0) {
        const std::uintptr_t rec = g_ring + 0x20 + (std::uintptr_t)(tail & (k_cap - 1)) * k_stride;
        std::uint64_t head[3]{};
        std::uint32_t flag = 0;
        io().read_bytes(rec, head, sizeof(head));
        io().read(rec + 0x18, flag);
        if (flag == 1) {
            std::uint64_t begin = 0;
            std::uint64_t end = 0;
            std::string args;
            bool owned = false;
            if (plausible((std::uintptr_t)head[1]) && io().read(head[1], begin) && io().read(head[1] + 8, end) && end >= begin && end - begin < 0x50 * 16 && plausible((std::uintptr_t)begin)) {
                owned = true;
                const int n = (int)((end - begin) / Offsets::Variant::Size);
                for (int i = 0; i < n; ++i) {
                    std::uint8_t raw[Offsets::Variant::Size]{};
                    if (!io().read_bytes(begin + (std::uint64_t)i * Offsets::Variant::Size, raw, sizeof(raw))) break;
                    variant::Value value;
                    variant::decode(raw, value);
                    if (i) args += ", ";
                    args += from_value(value);
                }
            }
            push_row(false, path_of(head[0]), args);
            if (owned && head[2]) {
                std::uint64_t ret = 0;
                gate::call(module() + Offsets::Alloc::SharedRelease, head[2], 0, 0, 0, &ret);
            }
            const std::uint32_t zero = 0;
            io().write_bytes(rec + 0x18, &zero, 4);
        }
        ++tail;
    }
}

void loop() {
    while (!g_stop.load()) {
        drain();
        Sleep(2);
    }
}

int l_start(lua_State* L) {
    g_on.store(true);
    if (!g_ring) g_ring = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, 0x4000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_ring) return luaL_error(L, "remotespy: alloc");
    hook_name("FireServer");
    hook_name("InvokeServer");
    if (!g_thread.joinable()) {
        g_stop.store(false);
        g_thread = std::thread(loop);
    }
    const std::uint64_t dm = datamodel();
    if (dm) {
        watch_tree(L, dm, 0);
        push_instance(L, dm);
        lua_getfield(L, -1, "DescendantAdded");
        if (lua_isuserdata(L, -1)) {
            lua_getfield(L, -1, "Connect");
            lua_pushvalue(L, -2);
            lua_pushcfunction(L, on_added);
            if (lua_pcall(L, 2, 0, 0) != LUA_OK) lua_pop(L, 1);
        }
        lua_pop(L, 2);
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_stop(lua_State* L) {
    g_on.store(false);
    lua_pushboolean(L, 1);
    return 1;
}

int l_clear(lua_State*) {
    clear();
    return 0;
}

int l_get(lua_State* L) {
    std::deque<Row> rows;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        rows = g_rows;
    }
    lua_createtable(L, (int)rows.size(), 0);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, rows[i].incoming ? "in" : "out");
        lua_setfield(L, -2, "dir");
        lua_pushlstring(L, rows[i].path.data(), rows[i].path.size());
        lua_setfield(L, -2, "path");
        lua_pushlstring(L, rows[i].args.data(), rows[i].args.size());
        lua_setfield(L, -2, "args");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}
} // namespace

void open(lua_State* L) {
    lua_newtable(L);
    lua_pushcfunction(L, l_start);
    lua_setfield(L, -2, "start");
    lua_pushcfunction(L, l_stop);
    lua_setfield(L, -2, "stop");
    lua_pushcfunction(L, l_clear);
    lua_setfield(L, -2, "clear");
    lua_pushcfunction(L, l_get);
    lua_setfield(L, -2, "get");
    lua_setglobal(L, "remotespy");
}

void shutdown() {
    g_on.store(false);
    g_stop.store(true);
    if (g_thread.joinable()) g_thread.join();
    for (const Slot& s : g_slots) gate::write_protected(s.at, &s.orig, sizeof(s.orig));
    g_slots.clear();
}

std::string text() {
    std::lock_guard<std::mutex> lock(g_mu);
    std::string out;
    for (const Row& row : g_rows) {
        out += row.incoming ? "-- in " : "";
        out += row.path;
        out += row.incoming ? ":OnClientEvent(" : ":FireServer(";
        out += row.args;
        out += ")\n";
    }
    return out;
}

void clear() {
    std::lock_guard<std::mutex> lock(g_mu);
    g_rows.clear();
}
} // namespace cheat::luavm::game::spy
