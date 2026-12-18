#include "signal.h"
#include "../instance.h"
#include "../props.h"
#include "../variant/variant.h"
#include "../../core/link.h"
#include "../../core/vm.h"
#include "../../gate/call-many/call_many.h"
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
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace cheat::luavm::game::signal {
namespace {
constexpr const char* k_sig = "cheat.Signal";
constexpr const char* k_conn = "cheat.Connection";
constexpr int k_cap = 256;
constexpr std::uint32_t k_stride = 0x2A0;
constexpr int k_args = 8;
constexpr int k_max = 1024;
constexpr int k_budget = 96;
constexpr long long k_gap_ms = 3;

// buffer, sync, dtor, vec, span: the target vtable entries and the invoke thunks, built by tools/signal-thunk
constexpr std::uint8_t k_thunk[] = {
    0x31, 0xC0, 0x48, 0x89, 0x02, 0x48, 0x89, 0x42, 0x08, 0x48, 0x89, 0x42, 0x10, 0xC3, 0x31, 0xC0, 0xC3, 0xC3, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCB, 0x4C, 0x8B, 0x2A, 0x48, 0x8B, 0x42, 0x08, 0x4C, 0x29, 0xE8, 0x0F, 0x82, 0xF8, 0x00, 0x00, 0x00, 0x31, 0xD2, 0x48, 0xC7, 0xC1, 0x50, 0x00, 0x00, 0x00, 0x48, 0xF7, 0xF1, 0x49, 0x89, 0xC4, 0xE9, 0x1E, 0x00, 0x00, 0x00, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCB, 0x4C, 0x8B, 0x2A, 0x44, 0x8B, 0x62, 0x08, 0xE9, 0x00, 0x00, 0x00, 0x00, 0x49, 0x83, 0xFC, 0x08, 0x0F, 0x82, 0x07, 0x00, 0x00, 0x00, 0x49, 0xC7, 0xC4, 0x08, 0x00, 0x00, 0x00, 0x4D, 0x85, 0xE4, 0x0F, 0x84, 0x09, 0x00, 0x00, 0x00, 0x4D, 0x85, 0xED, 0x0F, 0x84, 0xA3, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x7B, 0x08, 0x83, 0x7F, 0x04, 0x00, 0x0F, 0x84, 0x95, 0x00, 0x00, 0x00, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xF0, 0x0F, 0xC1, 0x07, 0x23, 0x47, 0x0C, 0x8B, 0x4F, 0x10, 0x0F, 0xAF, 0xC1, 0x4C, 0x8B, 0x7F, 0x18, 0x49, 0x01, 0xC7, 0x31, 0xC0, 0xBA, 0x01, 0x00, 0x00, 0x00, 0xF0, 0x41, 0x0F, 0xB1, 0x17, 0x0F, 0x85, 0x66, 0x00, 0x00, 0x00, 0xE9, 0x75, 0x00, 0x00, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x45, 0x31, 0xF6, 0x4D, 0x39, 0xE6, 0x0F, 0x84, 0x43, 0x00, 0x00, 0x00, 0x49, 0x6B, 0xCE, 0x50, 0x49, 0x8D, 0x74, 0x0D, 0x00, 0x49, 0x8D, 0x7C, 0x0F, 0x10, 0x48, 0x8B, 0x06, 0x48, 0x89, 0x07, 0x48, 0x8B, 0x46, 0x08, 0x48, 0x85, 0xC0, 0x0F, 0x84, 0x1A, 0x00, 0x00, 0x00, 0x48, 0x89, 0x47, 0x08, 0x48, 0x8B, 0x00, 0x48, 0x85, 0xC0, 0x0F, 0x84, 0x0A, 0x00, 0x00, 0x00, 0x48, 0x8D, 0x4E, 0x10, 0x48, 0x8D, 0x57, 0x10, 0xFF, 0xD0, 0x49, 0xFF, 0xC6, 0xE9, 0xB4, 0xFF, 0xFF, 0xFF, 0x41, 0xC7, 0x07, 0x02, 0x00, 0x00, 0x00, 0xE9, 0x04, 0x00, 0x00, 0x00, 0xF0, 0xFF, 0x47, 0x08, 0x48, 0x83, 0xC4, 0x20, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5B, 0xC3, 0x8B, 0x43, 0x10, 0x41, 0x89, 0x47, 0x04, 0x8B, 0x43, 0x18, 0x41, 0x89, 0x47, 0x0C, 0x45, 0x89, 0x67, 0x08, 0xE9, 0x7A, 0xFF, 0xFF, 0xFF,
};
constexpr std::size_t k_buffer = 0x00;
constexpr std::size_t k_sync = 0x0E;
constexpr std::size_t k_dtor = 0x11;
constexpr std::size_t k_vec = 0x12;
constexpr std::size_t k_span = 0x48;

struct Sig {
    std::uint64_t inst;
    std::uintptr_t desc;
    char filter[96];
};

struct ConnU {
    int id;
    std::uint32_t gen;
};

struct Event {
    int id = 0;
    std::vector<variant::Value> args;
};

struct Conn {
    lua_State* L = nullptr;
    int cb = LUA_NOREF;
    std::uint32_t gen = 0;
    bool once = false;
    bool on = false;
    bool wait = false;
    bool ready = false;
    bool diff = false;
    bool dead = false;
    std::uint32_t dead_at = 0;
    std::uint64_t inst = 0;
    std::uintptr_t desc = 0;
    std::uintptr_t node = 0;
    std::uint64_t saved = 0;
    bool paused = false;
    std::string filter;
    std::string last;
    bool have = false;
    std::vector<variant::Value> result;
};

struct Inbox {
    lua_State* L = nullptr;
    std::deque<Event> q;
};

std::mutex g_mu;
std::vector<Conn> g_conn;
std::deque<Inbox> g_inbox;
std::mutex g_connect_mu;
std::uintptr_t g_mem = 0;
std::uintptr_t g_cave = 0;
std::thread g_thread;
std::atomic<bool> g_stop{ false };
std::atomic<std::uint32_t> g_rtail{ 0 };
const char* g_fail = nullptr;

std::uintptr_t ring_at() { return g_mem; }
std::uintptr_t slots_at() { return g_mem + 0x40; }
std::uintptr_t vt_at() { return g_mem + 0x2A080; }
std::uintptr_t cvt_at() { return g_mem + 0x2A0C0; }
std::uintptr_t ctrl_at() { return g_mem + 0x2A0E0; }
std::uintptr_t target_at(int id) { return g_mem + 0x2A100 + (std::uintptr_t)(id - 1) * 0x20; }
std::uintptr_t temp_at() { return g_mem + 0x32100; }

bool code_ptr(std::uintptr_t p) { return p >= module() && p < module() + module_size(); }

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::uint32_t read_widx() {
    std::uint32_t w = 0;
    if (g_mem) io().read(ring_at(), w);
    return w;
}

void disable_node(std::uintptr_t node) {
    if (!node) return;
    const std::uint64_t zero = 0;
    io().write_bytes(node + 0x20, &zero, sizeof(zero));
}

Inbox* inbox_of(lua_State* L) {
    for (Inbox& b : g_inbox)
        if (b.L == L) return &b;
    return nullptr;
}

void route(const Event& ev, bool match_filter) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (ev.id <= 0 || ev.id > (int)g_conn.size()) return;
    const Conn& c = g_conn[(std::size_t)ev.id - 1];
    if (!c.on || c.dead || !c.L) return;
    if (match_filter && !c.filter.empty()) {
        if (ev.args.empty() || ev.args[0].kind != variant::Value::Kind::text || ev.args[0].text != c.filter) return;
    }
    Inbox* box = inbox_of(c.L);
    if (!box) {
        g_inbox.emplace_back();
        box = &g_inbox.back();
        box->L = c.L;
    }
    box->q.push_back(ev);
}

void take(std::uintptr_t slot, const std::uint32_t (&head)[4], std::vector<gate::Cmd>& frees) {
    const int id = (int)head[1];
    const std::uint32_t gen = head[3];
    std::uint32_t nargs = head[2];
    if (nargs > (std::uint32_t)k_args) nargs = k_args;
    std::vector<std::uint8_t> raw((std::size_t)nargs * Offsets::Variant::Size);
    if (nargs && !io().read_bytes(slot + 0x10, raw.data(), raw.size())) return;
    bool wanted = false;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (id > 0 && id <= (int)g_conn.size()) {
            const Conn& c = g_conn[(std::size_t)id - 1];
            wanted = c.on && !c.dead && c.L && c.gen == gen;
        }
    }
    Event ev;
    ev.id = id;
    for (std::uint32_t a = 0; a < nargs; ++a) {
        const std::uint8_t* arg = raw.data() + (std::size_t)a * Offsets::Variant::Size;
        if (wanted) {
            variant::Value v;
            variant::decode(arg, v);
            ev.args.push_back(std::move(v));
        }
        const std::uintptr_t fn = variant::destroy_fn(arg);
        if (!fn) continue;
        gate::Cmd c;
        c.fn = fn;
        c.a0 = slot + 0x10 + (std::uintptr_t)a * Offsets::Variant::Size + Offsets::Variant::Storage;
        frees.push_back(c);
    }
    if (wanted) route(ev, true);
}

bool drain() {
    std::uint32_t widx = 0;
    if (!io().read(ring_at(), widx)) return false;
    const std::uint32_t before = g_rtail.load();
    std::uint32_t tail = before;
    if (tail == widx) return false;
    if (widx - tail > (std::uint32_t)k_cap) tail = widx - (std::uint32_t)k_cap;
    static long long gap_since = 0;
    std::vector<gate::Cmd> frees;
    std::vector<std::uintptr_t> done;
    for (int budget = k_budget; tail != widx && budget > 0; --budget) {
        const std::uintptr_t slot = slots_at() + (std::uintptr_t)(tail & (std::uint32_t)(k_cap - 1)) * k_stride;
        std::uint32_t head[4]{};
        if (!io().read_bytes(slot, head, sizeof(head))) break;
        if (head[0] == 1) break;
        if (head[0] != 2) {
            const long long now = now_ms();
            if (!gap_since) {
                gap_since = now;
                break;
            }
            if (now - gap_since < k_gap_ms) break;
            gap_since = 0;
            ++tail;
            continue;
        }
        gap_since = 0;
        take(slot, head, frees);
        done.push_back(slot);
        ++tail;
    }
    g_rtail.store(tail);
    if (!frees.empty()) gate::call_many(frees);
    const std::uint32_t zero = 0;
    for (std::uintptr_t slot : done) io().write_bytes(slot, &zero, sizeof(zero));
    return tail != before;
}

void pump() {
    while (!g_stop.load()) {
        bool worked = false;
        try {
            worked = drain();
        } catch (...) {
        }
        if (!worked) Sleep(1);
    }
}

bool install() {
    if (g_cave) return true;
    if (!gate::ready()) { g_fail = "signal: gate"; return false; }
    if (!g_mem) g_mem = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, 0x40000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_mem) { g_fail = "signal: alloc"; return false; }
    const std::uintptr_t cave = gate::find_dll_cave(sizeof(k_thunk));
    if (!cave || !gate::write_protected(cave, k_thunk, sizeof(k_thunk))) { g_fail = "signal: cave"; return false; }
    FlushInstructionCache(io().handle(), (void*)cave, sizeof(k_thunk));
    for (std::size_t at : { k_buffer, k_sync, k_dtor, k_vec, k_span }) gate::mark_cfg(cave + at);
    const std::uint64_t vt[5] = { cave + k_dtor, cave + k_sync, cave + k_vec, cave + k_span, cave + k_buffer };
    const std::uint64_t cvt[2] = { cave + k_dtor, cave + k_dtor };
    std::uint8_t ctrl[0x20]{};
    const std::uint64_t cv = cvt_at();
    const std::uint32_t uses = 0x10000000;
    std::memcpy(ctrl, &cv, 8);
    std::memcpy(ctrl + 8, &uses, 4);
    std::memcpy(ctrl + 12, &uses, 4);
    std::uint8_t head[0x20]{};
    const std::uint32_t enabled = 1;
    const std::uint32_t mask = k_cap - 1;
    const std::uint32_t stride = k_stride;
    const std::uint64_t slots = slots_at();
    std::memcpy(head + 4, &enabled, 4);
    std::memcpy(head + 0x0C, &mask, 4);
    std::memcpy(head + 0x10, &stride, 4);
    std::memcpy(head + 0x18, &slots, 8);
    const bool ok = io().write_bytes(vt_at(), vt, sizeof(vt)) && io().write_bytes(cvt_at(), cvt, sizeof(cvt)) && io().write_bytes(ctrl_at(), ctrl, sizeof(ctrl)) && io().write_bytes(ring_at(), head, sizeof(head));
    if (!ok) { g_fail = "signal: write"; return false; }
    g_cave = cave;
    g_rtail.store(0);
    g_stop.store(false);
    g_thread = std::thread(pump);
    return true;
}

bool native_connect(std::uint64_t inst, std::uintptr_t desc, int id, std::uint32_t gen, std::uintptr_t& node) {
    node = 0;
    std::lock_guard<std::mutex> lock(g_connect_mu);
    if (!install()) return false;
    std::uintptr_t table = 0;
    std::uintptr_t fn = 0;
    if (!io().read(desc, table) || !io().read(table + 8, fn) || !code_ptr(fn)) { g_fail = "signal: connect"; return false; }
    const std::uintptr_t target = target_at(id);
    const std::uint64_t obj[4] = { vt_at(), ring_at(), (std::uint64_t)id, gen };
    const std::uint64_t sp[2] = { target, ctrl_at() };
    std::uint8_t str[0x20]{};
    const std::uint64_t cap = 15;
    std::memcpy(str + 0x18, &cap, 8);
    const std::uint64_t zero = 0;
    const std::uintptr_t temp = temp_at();
    if (!io().write_bytes(target, obj, sizeof(obj)) || !io().write_bytes(temp, &zero, 8) || !io().write_bytes(temp + 0x10, sp, sizeof(sp)) || !io().write_bytes(temp + 0x30, str, sizeof(str))) {
        g_fail = "signal: target";
        return false;
    }
    std::uint64_t ret = 0;
    if (!gate::call(fn, desc, temp, inst, temp + 0x10, &ret, temp + 0x30)) { g_fail = gate::status(); return false; }
    if (!io().read(temp, node) || !plausible(node)) { g_fail = "signal: no node"; return false; }
    return true;
}

Sig* check_sig(lua_State* L, int idx) { return static_cast<Sig*>(luaL_checkudata(L, idx, k_sig)); }

void push_sig(lua_State* L, std::uint64_t inst, std::uintptr_t desc, const char* filter) {
    Sig* s = static_cast<Sig*>(lua_newuserdatauv(L, sizeof(Sig), 0));
    s->inst = inst;
    s->desc = desc;
    std::memset(s->filter, 0, sizeof(s->filter));
    if (filter) {
        const std::size_t n = std::strlen(filter);
        std::memcpy(s->filter, filter, n < sizeof(s->filter) ? n : sizeof(s->filter) - 1);
    }
    luaL_setmetatable(L, k_sig);
}

// a connection that is over: it stops firing and its id is handed out again once the ring has gone past it
void retire(lua_State* L, int id) {
    const std::uint32_t w = read_widx();
    std::uintptr_t node = 0;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (id <= 0 || id > (int)g_conn.size()) return;
        Conn& c = g_conn[(std::size_t)id - 1];
        if (c.dead) return;
        node = c.node;
        c.on = false;
        c.wait = false;
        c.dead = true;
        c.dead_at = w;
        c.L = nullptr;
        if (c.cb != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, c.cb);
        c.cb = LUA_NOREF;
    }
    disable_node(node);
}

int conn_flip(lua_State* L) {
    const ConnU* c = static_cast<ConnU*>(luaL_checkudata(L, 1, k_conn));
    const bool enable = lua_toboolean(L, lua_upvalueindex(1)) != 0;
    std::uintptr_t node = 0;
    std::uint64_t saved = 0;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (c->id <= 0 || c->id > (int)g_conn.size()) return 0;
        Conn& slot = g_conn[(std::size_t)c->id - 1];
        if (slot.gen != c->gen || slot.dead) return 0;
        node = slot.node;
        if (!enable) {
            std::uint64_t cur = 0;
            if (node) io().read(node + 0x20, cur);
            if (cur) slot.saved = cur;
            slot.paused = true;
            saved = 0;
        } else {
            saved = slot.saved;
            slot.paused = false;
        }
    }
    if (!node) return 0;
    const std::uint64_t value = enable ? saved : 0;
    io().write_bytes(node + 0x20, &value, sizeof(value));
    return 0;
}

int conn_fire(lua_State* L) {
    const ConnU* c = static_cast<ConnU*>(luaL_checkudata(L, 1, k_conn));
    int cb = LUA_NOREF;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (c->id <= 0 || c->id > (int)g_conn.size()) return 0;
        const Conn& slot = g_conn[(std::size_t)c->id - 1];
        if (slot.gen != c->gen || slot.dead || slot.cb == LUA_NOREF) return 0;
        cb = slot.cb;
    }
    const int n = lua_gettop(L) - 1;
    lua_rawgeti(L, LUA_REGISTRYINDEX, cb);
    lua_insert(L, 2);
    lua_remove(L, 1);
    if (lua_pcall(L, n, 0, 0) != LUA_OK) {
        std::size_t len = 0;
        const char* msg = luaL_tolstring(L, -1, &len);
        log(Level::err, std::string("[signal] ") + std::string(msg, len));
        lua_pop(L, 2);
    }
    return 0;
}

int conn_off(lua_State* L) {
    const ConnU* c = static_cast<ConnU*>(luaL_checkudata(L, 1, k_conn));
    bool mine = false;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        mine = c->id > 0 && c->id <= (int)g_conn.size() && g_conn[(std::size_t)c->id - 1].gen == c->gen;
    }
    if (mine) {
        std::uintptr_t node = 0;
        {
            std::lock_guard<std::mutex> lock(g_mu);
            if (c->id > 0 && c->id <= (int)g_conn.size()) node = g_conn[(std::size_t)c->id - 1].node;
        }
        disable_node(node);
        retire(L, c->id);
    }
    return 0;
}

int conn_index(lua_State* L) {
    const ConnU* c = static_cast<ConnU*>(luaL_checkudata(L, 1, k_conn));
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Disconnect") || !std::strcmp(key, "disconnect")) { lua_pushcfunction(L, conn_off); return 1; }
    if (!std::strcmp(key, "Fire")) { lua_pushcfunction(L, conn_fire); return 1; }
    if (!std::strcmp(key, "Disable")) {
        lua_pushboolean(L, 0);
        lua_pushcclosure(L, conn_flip, 1);
        return 1;
    }
    if (!std::strcmp(key, "Enable")) {
        lua_pushboolean(L, 1);
        lua_pushcclosure(L, conn_flip, 1);
        return 1;
    }
    if (!std::strcmp(key, "Connected")) {
        bool on = false;
        std::lock_guard<std::mutex> lock(g_mu);
        if (c->id > 0 && c->id <= (int)g_conn.size()) {
            const Conn& slot = g_conn[(std::size_t)c->id - 1];
            on = slot.gen == c->gen && slot.on && !slot.dead;
        }
        lua_pushboolean(L, on);
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int sig_index(lua_State* L);

void ensure_mt(lua_State* L) {
    if (luaL_newmetatable(L, k_sig)) {
        lua_pushcfunction(L, sig_index);
        lua_setfield(L, -2, "__index");
    }
    lua_pop(L, 1);
    if (luaL_newmetatable(L, k_conn)) {
        lua_pushcfunction(L, conn_index);
        lua_setfield(L, -2, "__index");
    }
    lua_pop(L, 1);
}

int add_conn(lua_State* L, const Sig* s, int cb, bool once, bool wait, std::uint32_t& gen) {
    std::lock_guard<std::mutex> lock(g_mu);
    const std::uint32_t tail = g_rtail.load();
    int id = 0;
    for (int i = 0; i < (int)g_conn.size(); ++i) {
        const Conn& c = g_conn[(std::size_t)i];
        if (c.dead && (std::int32_t)(tail - c.dead_at) >= 0) { id = i + 1; break; }
    }
    if (!id) {
        if ((int)g_conn.size() >= k_max) return 0;
        g_conn.emplace_back();
        id = (int)g_conn.size();
    }
    Conn& slot = g_conn[(std::size_t)id - 1];
    const std::uint32_t next = slot.gen + 1;
    slot = Conn();
    slot.gen = next;
    slot.L = L;
    slot.cb = cb;
    slot.once = once;
    slot.wait = wait;
    slot.on = true;
    slot.inst = s->inst;
    slot.desc = s->desc;
    slot.filter = s->filter;
    gen = next;
    return id;
}

void push_conn(lua_State* L, int id, std::uint32_t gen) {
    ConnU* c = static_cast<ConnU*>(lua_newuserdatauv(L, sizeof(ConnU), 0));
    c->id = id;
    c->gen = gen;
    luaL_setmetatable(L, k_conn);
}

int connect_to(lua_State* L, bool once) {
    const Sig* s = check_sig(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    ensure_mt(L);
    lua_pushvalue(L, 2);
    const int cb = luaL_ref(L, LUA_REGISTRYINDEX);
    std::uint32_t gen = 0;
    const int id = add_conn(L, s, cb, once, false, gen);
    if (!id) {
        luaL_unref(L, LUA_REGISTRYINDEX, cb);
        return luaL_error(L, "too many connections");
    }
    std::uintptr_t node = 0;
    if (!native_connect(s->inst, s->desc, id, gen, node)) {
        if (!s->filter[0]) {
            retire(L, id);
            return luaL_error(L, "connect failed: %s", g_fail ? g_fail : gate::status());
        }
        std::lock_guard<std::mutex> lock(g_mu);
        g_conn[(std::size_t)id - 1].diff = true;
        push_conn(L, id, gen);
        return 1;
    }
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_conn[(std::size_t)id - 1].node = node;
    }
    push_conn(L, id, gen);
    return 1;
}

int sig_connect(lua_State* L) { return connect_to(L, false); }
int sig_once(lua_State* L) { return connect_to(L, true); }

void poll_inbox(lua_State* L);

int sig_wait(lua_State* L) {
    const Sig* s = check_sig(L, 1);
    std::uint32_t gen = 0;
    const int id = add_conn(L, s, LUA_NOREF, false, true, gen);
    if (!id) return luaL_error(L, "too many connections");
    std::uintptr_t node = 0;
    if (!native_connect(s->inst, s->desc, id, gen, node)) {
        retire(L, id);
        return luaL_error(L, "connect failed: %s", g_fail ? g_fail : gate::status());
    }
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_conn[(std::size_t)id - 1].node = node;
    }
    for (;;) {
        if (stopping()) {
            retire(L, id);
            return luaL_error(L, "unhooked");
        }
        poll(L);
        bool ready = false;
        std::vector<variant::Value> result;
        {
            std::lock_guard<std::mutex> lock(g_mu);
            Conn& c = g_conn[(std::size_t)id - 1];
            if (c.ready) {
                ready = true;
                result = std::move(c.result);
            }
        }
        if (ready) {
            retire(L, id);
            luaL_checkstack(L, (int)result.size() + 2, "signal wait");
            for (const variant::Value& v : result) variant::push(L, v);
            return (int)result.size();
        }
        Sleep(1);
    }
}

int sig_index(lua_State* L) {
    check_sig(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Connect") || !std::strcmp(key, "connect")) { lua_pushcfunction(L, sig_connect); return 1; }
    if (!std::strcmp(key, "Once") || !std::strcmp(key, "once")) { lua_pushcfunction(L, sig_once); return 1; }
    if (!std::strcmp(key, "Wait") || !std::strcmp(key, "wait")) { lua_pushcfunction(L, sig_wait); return 1; }
    lua_pushnil(L);
    return 1;
}

int l_changed(lua_State* L) {
    std::uint64_t inst = 0;
    if (!read_instance(L, 1, inst)) return luaL_error(L, "call methods with ':'");
    const char* name = luaL_checkstring(L, 2);
    reflect::Member m;
    if (!reflect::member(inst, "Changed", m) || m.type.find("EventDesc") == std::string::npos) return luaL_error(L, "Changed is not available");
    ensure_mt(L);
    push_sig(L, inst, m.desc, name);
    return 1;
}

void deliver(lua_State* L, Event& ev) {
    int cb = LUA_NOREF;
    bool once = false;
    std::uintptr_t node = 0;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (ev.id <= 0 || ev.id > (int)g_conn.size()) return;
        Conn& c = g_conn[(std::size_t)ev.id - 1];
        if (!c.on || c.dead || c.L != L) return;
        if (c.wait) {
            if (c.ready) return;
            c.result = std::move(ev.args);
            c.ready = true;
            return;
        }
        cb = c.cb;
        once = c.once;
        node = c.node;
    }
    if (cb == LUA_NOREF) return;
    if (once) disable_node(node);
    lua_rawgeti(L, LUA_REGISTRYINDEX, cb);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    luaL_checkstack(L, (int)ev.args.size() + 4, "signal event");
    for (const variant::Value& v : ev.args) variant::push(L, v);
    if (lua_pcall(L, (int)ev.args.size(), 0, 0) != LUA_OK) {
        std::size_t len = 0;
        const char* msg = luaL_tolstring(L, -1, &len);
        log(Level::err, std::string("[signal] ") + std::string(msg, len));
        lua_pop(L, 2);
    }
    if (once) retire(L, ev.id);
}

void poll_inbox(lua_State* L) {
    std::deque<Event> pending;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        Inbox* box = inbox_of(L);
        if (box) pending.swap(box->q);
    }
    for (Event& ev : pending) deliver(L, ev);
}

int l_readprop(lua_State* L) {
    const std::uint64_t inst = (std::uint64_t)lua_tointeger(L, 1);
    const char* name = lua_tostring(L, 2);
    if (!name || !props::get(L, inst, name)) lua_pushnil(L);
    return 1;
}

// properties whose Changed signal could not be connected: compare the value every poll
void poll_diff(lua_State* L) {
    std::vector<int> ids;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (int i = 0; i < (int)g_conn.size(); ++i) {
            const Conn& c = g_conn[(std::size_t)i];
            if (c.on && c.diff && !c.dead && c.L == L) ids.push_back(i + 1);
        }
    }
    for (int id : ids) {
        std::uint64_t inst = 0;
        std::string filter;
        std::string last;
        bool have = false;
        {
            std::lock_guard<std::mutex> lock(g_mu);
            const Conn& c = g_conn[(std::size_t)id - 1];
            if (!c.on || c.dead) continue;
            inst = c.inst;
            filter = c.filter;
            last = c.last;
            have = c.have;
        }
        lua_pushcfunction(L, l_readprop);
        lua_pushinteger(L, (lua_Integer)inst);
        lua_pushlstring(L, filter.data(), filter.size());
        if (lua_pcall(L, 2, 1, 0) != LUA_OK) {
            lua_pop(L, 1);
            continue;
        }
        std::size_t len = 0;
        const char* text = luaL_tolstring(L, -1, &len);
        const std::string now(text, len);
        lua_pop(L, 2);
        {
            std::lock_guard<std::mutex> lock(g_mu);
            Conn& c = g_conn[(std::size_t)id - 1];
            c.last = now;
            c.have = true;
        }
        if (!have || now == last) continue;
        Event ev;
        ev.id = id;
        variant::Value name;
        name.kind = variant::Value::Kind::text;
        name.text = filter;
        ev.args.push_back(std::move(name));
        deliver(L, ev);
    }
}
} // namespace

int l_getconnections(lua_State* L) {
    const Sig* s = check_sig(L, 1);
    ensure_mt(L);
    std::vector<std::pair<int, std::uint32_t>> list;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (int i = 0; i < (int)g_conn.size(); ++i) {
            const Conn& c = g_conn[(std::size_t)i];
            if (c.dead || c.inst != s->inst || c.desc != s->desc) continue;
            list.push_back({ i + 1, c.gen });
        }
    }
    lua_createtable(L, (int)list.size(), 0);
    for (std::size_t i = 0; i < list.size(); ++i) {
        push_conn(L, list[i].first, list[i].second);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

void open(lua_State* L) {
    ensure_mt(L);
    lua_pushcfunction(L, l_getconnections);
    lua_setglobal(L, "getconnections");
}

bool index(lua_State* L, std::uint64_t inst, const char* key) {
    if (!std::strcmp(key, "GetPropertyChangedSignal")) { lua_pushcfunction(L, l_changed); return true; }
    reflect::Member m;
    if (!reflect::member(inst, key, m)) return false;
    const bool remote = m.type.find("RemoteEventDesc") != std::string::npos;
    if (remote) {
        if (std::strcmp(key, "CharacterAdded") && std::strcmp(key, "CharacterRemoving") && std::strcmp(key, "CharacterAppearanceLoaded")) return false;
    } else if (m.type.find("EventDesc") == std::string::npos) return false;
    ensure_mt(L);
    push_sig(L, inst, m.desc, nullptr);
    return true;
}

void poll(lua_State* L) {
    poll_diff(L);
    poll_inbox(L);
}

void changed(lua_State* L, std::uint64_t inst, const char* name) {
    if (!name || !name[0]) return;
    reflect::Member m;
    if (!reflect::member(inst, "Changed", m)) return;
    std::vector<int> ids;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (int i = 0; i < (int)g_conn.size(); ++i) {
            const Conn& c = g_conn[(std::size_t)i];
            if (!c.on || c.dead || c.L != L || c.inst != inst || c.desc != m.desc) continue;
            if (!c.filter.empty() && c.filter != name) continue;
            ids.push_back(i + 1);
        }
    }
    for (int id : ids) {
        Event ev;
        ev.id = id;
        variant::Value arg;
        arg.kind = variant::Value::Kind::text;
        arg.text = name;
        ev.args.push_back(std::move(arg));
        route(ev, false);
    }
    if (!ids.empty()) poll(L);
}

void release(lua_State* L) {
    const std::uint32_t w = read_widx();
    std::vector<std::uintptr_t> nodes;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (Conn& c : g_conn) {
            if (c.L != L || c.dead) continue;
            if (c.node) nodes.push_back(c.node);
            c.on = false;
            c.wait = false;
            c.dead = true;
            c.dead_at = w;
            c.L = nullptr;
            if (c.cb != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, c.cb);
            c.cb = LUA_NOREF;
        }
        for (auto it = g_inbox.begin(); it != g_inbox.end(); ++it) {
            if (it->L != L) continue;
            g_inbox.erase(it);
            break;
        }
    }
    for (std::uintptr_t node : nodes) disable_node(node);
}

void shutdown() {
    g_stop.store(true);
    if (g_thread.joinable()) g_thread.join();
    std::vector<std::uintptr_t> nodes;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (Conn& c : g_conn)
            if (c.node && !c.dead) nodes.push_back(c.node);
        g_conn.clear();
        g_inbox.clear();
    }
    for (std::uintptr_t node : nodes) disable_node(node);
    if (g_mem) {
        const std::uint32_t zero = 0;
        io().write_bytes(ring_at() + 4, &zero, 4);
    }
    g_cave = 0;
    g_mem = 0;
}
} // namespace cheat::luavm::game::signal
