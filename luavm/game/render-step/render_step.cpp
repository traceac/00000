#include "render_step.h"
#include "../../core/link.h"
#include "../../core/vm.h"
#include "../../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::luavm::render_step {
namespace {

static_assert(Offsets::RenderJob::FrameDt == Offsets::RenderJob::FrameDtAlt + 8);

struct Link {
    int id = 0;
    int ref = LUA_NOREF;
    bool on = false;
};

struct Slot {
    lua_State* L = nullptr;
    int waiting = 0;
    int next_id = 1;
    bool in_cb = false;
    bool in_once = false;
    double time = 0;
    double dt = 0;
    std::vector<Link> links;
};

std::mutex g_mu;
std::deque<Slot> g_slot;
int g_hold = 0;
std::uintptr_t g_job = 0;
std::uintptr_t g_mod = 0;
std::uint64_t g_bits = 0;
double g_time = 0;
double g_span = 1.0 / 60.0;
DWORD g_mark = 0;
DWORD g_look = 0;
bool g_have = false;
bool g_mark_on = false;
std::atomic<bool> g_stop{ false };
const char* g_note = nullptr;
const char* g_fail = nullptr;
thread_local DeadFn t_dead = nullptr;

bool dead() { return t_dead && t_dead(); }

void note(const char* s) {
    if (g_note && std::strcmp(g_note, s) == 0) return;
    g_note = s;
    log(Level::out, std::string("[renderstep] ") + s);
}

bool ok_addr(std::uintptr_t a) { return a >= 0x10000ull && a < 0x00007FFFFFFFFFFFull; }

bool frame_dt(double d) { return d > 1.0e-4 && d < 0.5; }

std::uintptr_t base_of() {
    const std::uintptr_t b = module();
    return b ? b : g_mod;
}

std::uintptr_t find_job(std::uintptr_t base) {
    if (!base) return 0;
    std::uintptr_t ts = 0;
    if (!io().read(base + Offsets::TaskScheduler::Pointer, ts) || !ok_addr(ts)) return 0;
    std::uintptr_t a = 0;
    std::uintptr_t b = 0;
    io().read(ts + Offsets::TaskScheduler::JobStart, a);
    io().read(ts + Offsets::TaskScheduler::JobEnd, b);
    if (!ok_addr(a) || b <= a || (b - a) > 0x2000) return 0;
    std::uintptr_t best = 0;
    int best_r = 0;
    const int count = (int)((b - a) / 8);
    for (int i = 0; i < count && i < 128; ++i) {
        std::uintptr_t job = 0;
        if (!io().read(a + (std::uintptr_t)i * 8, job) || !ok_addr(job)) continue;
        std::string name;
        if (!read_string(job + Offsets::TaskScheduler::JobName, name)) continue;
        if (name.find("Render") == std::string::npos) continue;
        if (name.find("Pre") != std::string::npos) continue;
        int r = name == "RenderJob" ? 4 : name == "Render" ? 2 : 1;
        double pair[2]{};
        if (io().read_bytes(job + Offsets::RenderJob::FrameDtAlt, pair, sizeof(pair)) && (frame_dt(pair[0]) || frame_dt(pair[1]))) r += 2;
        if (r > best_r) {
            best_r = r;
            best = job;
        }
    }
    return best;
}

bool read_pair(std::uintptr_t job, double* pair) {
    return job && io().read_bytes(job + Offsets::RenderJob::FrameDtAlt, pair, sizeof(double) * 2);
}

void publish(double step) {
    if (!frame_dt(step)) step = frame_dt(g_span) ? g_span : (1.0 / 60.0);
    if (step > 0.1) step = 0.1;
    g_time += step;
    g_mark = GetTickCount();
    g_mark_on = true;
}

void observe() {
    const DWORD now = GetTickCount();
    double pair[2]{};
    bool got = read_pair(g_job, pair);
    if (!got && (DWORD)(now - g_look) >= 50) {
        g_look = now;
        const std::uintptr_t found = find_job(base_of());
        if (found != g_job) g_have = false;
        g_job = found;
        got = read_pair(g_job, pair);
        note(got ? "on" : "no job");
    }
    double step = g_span;
    std::uint64_t bits = g_bits;
    if (got) {
        if (frame_dt(pair[1])) step = pair[1];
        else if (frame_dt(pair[0])) step = pair[0];
        g_span = step;
        std::memcpy(&bits, &pair[1], sizeof(bits));
    }
    if (!g_have) {
        g_bits = bits;
        g_have = true;
        g_mark = now;
        g_mark_on = true;
        return;
    }
    if (got && bits != g_bits) {
        g_bits = bits;
        publish(step);
        return;
    }
    DWORD pace = (DWORD)(g_span * 1000.0);
    if (pace < 1) pace = 1;
    if (g_mark_on && (DWORD)(now - g_mark) < pace) return;
    publish(step);
}

bool take(Slot* s) {
    observe();
    if (!(g_time > s->time)) return false;
    double d = g_time - s->time;
    if (d > 0.1) d = 0.1;
    s->dt = d;
    s->time = g_time;
    return true;
}

Slot* find(lua_State* L) {
    for (Slot& s : g_slot)
        if (s.L == L) return &s;
    return nullptr;
}

bool any(const Slot& s) {
    for (const Link& l : s.links)
        if (l.on) return true;
    return false;
}

void drop(Slot* s) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (s->L && g_hold > 0) --g_hold;
    s->links.clear();
    s->L = nullptr;
    s->waiting = 0;
    s->in_cb = false;
    s->in_once = false;
    s->time = 0;
}

Slot* acquire(lua_State* L) {
    g_fail = nullptr;
    if (Slot* s = find(L)) return s;
    std::lock_guard<std::mutex> lock(g_mu);
    if (Slot* s = find(L)) return s;
    if (g_stop.load()) { g_fail = "RenderStepped stopped"; return nullptr; }
    if (!io().attached() && !cheat::luavm::open()) { g_fail = "RenderStepped: no process"; return nullptr; }
    Slot* slot = nullptr;
    for (Slot& cur : g_slot)
        if (!cur.L) { slot = &cur; break; }
    if (!slot) {
        g_slot.emplace_back();
        slot = &g_slot.back();
    }
    Slot& s = *slot;
    s = {};
    s.L = L;
    observe();
    s.time = g_time;
    ++g_hold;
    return &s;
}

void fire(Slot* s) {
    const double dt = s->dt;
    s->in_cb = true;
    const int n = (int)s->links.size();
    lua_State* L = s->L;
    for (int i = 0; i < n; ++i) {
        if (i >= (int)s->links.size() || !s->links[(std::size_t)i].on) continue;
        lua_rawgeti(L, LUA_REGISTRYINDEX, s->links[(std::size_t)i].ref);
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); continue; }
        lua_pushnumber(L, dt);
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
            std::size_t len = 0;
            const char* msg = luaL_tolstring(L, -1, &len);
            log(Level::err, std::string("[renderstep] ") + std::string(msg, len));
            lua_pop(L, 2);
        }
    }
    s->in_cb = false;
}

bool wait_frame(Slot* s) {
    s->in_once = true;
    const DWORD t0 = GetTickCount();
    while (!dead() && !g_stop.load()) {
        if (!io().attached() && !cheat::luavm::open()) {
            Sleep(15);
            continue;
        }
        bool go = false;
        {
            std::lock_guard<std::mutex> lock(g_mu);
            go = take(s);
            // The job double can sit still. A step is still due on the clock.
            if (!go && (DWORD)(GetTickCount() - t0) >= 12) {
                double d = (double)(DWORD)(GetTickCount() - t0) / 1000.0;
                if (d > 0.1) d = 0.1;
                if (d < 0.001) d = 0.001;
                g_time += d;
                s->dt = d;
                s->time = g_time;
                g_mark = GetTickCount();
                g_mark_on = true;
                go = true;
            }
        }
        if (go) {
            s->in_once = false;
            return true;
        }
        Sleep(1);
    }
    s->in_once = false;
    return false;
}

constexpr const char* k_sig = "cheat.RenderStep";
constexpr const char* k_conn = "cheat.RenderConn";
static char k_key;

struct Conn { int id; };

int conn_off(lua_State* L);
int sig_connect(lua_State* L);
int sig_wait(lua_State* L);

int conn_index(lua_State* L) {
    const Conn* c = static_cast<const Conn*>(luaL_checkudata(L, 1, k_conn));
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Disconnect")) {
        lua_pushcfunction(L, conn_off);
        return 1;
    }
    if (!std::strcmp(key, "Connected")) {
        bool on = false;
        if (const Slot* s = find(L))
            for (const Link& l : s->links)
                if (l.id == c->id && l.on) on = true;
        lua_pushboolean(L, on);
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int sig_index(lua_State* L) {
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Connect") || !std::strcmp(key, "connect")) { lua_pushcfunction(L, sig_connect); return 1; }
    if (!std::strcmp(key, "Wait") || !std::strcmp(key, "wait")) { lua_pushcfunction(L, sig_wait); return 1; }
    lua_pushnil(L);
    return 1;
}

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

void push_sig(lua_State* L) {
    ensure_mt(L);
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &k_key) != LUA_TUSERDATA) {
        lua_pop(L, 1);
        lua_newuserdatauv(L, 1, 0);
        luaL_setmetatable(L, k_sig);
        lua_pushvalue(L, -1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &k_key);
    }
}

int conn_off(lua_State* L) {
    const Conn* c = static_cast<const Conn*>(luaL_checkudata(L, 1, k_conn));
    Slot* s = find(L);
    if (!s) return 0;
    for (Link& l : s->links) {
        if (l.id != c->id || !l.on) continue;
        l.on = false;
        if (l.ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, l.ref);
        l.ref = LUA_NOREF;
    }
    return 0;
}

int sig_connect(lua_State* L) {
    luaL_checkudata(L, 1, k_sig);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    Slot* s = acquire(L);
    if (!s) return luaL_error(L, g_fail ? g_fail : "RenderStepped");
    ++s->waiting;
    lua_pushvalue(L, 2);
    Link link;
    link.ref = luaL_ref(L, LUA_REGISTRYINDEX);
    link.id = s->next_id++;
    link.on = true;
    s->links.push_back(link);
    --s->waiting;
    Conn* c = static_cast<Conn*>(lua_newuserdatauv(L, sizeof(Conn), 0));
    c->id = link.id;
    luaL_setmetatable(L, k_conn);
    return 1;
}

int sig_wait(lua_State* L) {
    luaL_checkudata(L, 1, k_sig);
    if (Slot* cur = find(L)) {
        if (cur->in_cb) {
            lua_pushnumber(L, cur->dt);
            return 1;
        }
    }
    Slot* s = acquire(L);
    if (!s) return luaL_error(L, g_fail ? g_fail : "RenderStepped");
    ++s->waiting;
    const bool ok = wait_frame(s);
    --s->waiting;
    if (!ok) return luaL_error(L, "unhooked");
    fire(s);
    lua_pushnumber(L, s->dt);
    return 1;
}

} // namespace

void bind(DeadFn fn) { t_dead = fn; }

void open(lua_State* L) { ensure_mt(L); }

bool index(lua_State* L, std::uint64_t, const std::string& cls, const char* key) {
    if (cls != "RunService" || std::strcmp(key, "RenderStepped") != 0) return false;
    push_sig(L);
    return true;
}

void poll(lua_State* L) {
    Slot* s = find(L);
    if (!s || s->in_cb || s->in_once) return;
    if (!any(*s)) {
        if (s->waiting == 0) drop(s);
        return;
    }
    bool go = false;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (g_stop.load()) return;
        go = take(s);
    }
    if (go) fire(s);
}

bool once(lua_State* L) {
    Slot* s = find(L);
    if (!s) return false;
    if (!wait_frame(s)) return false;
    fire(s);
    return !dead();
}

void flush(lua_State*) {}

void release(lua_State* L) {
    Slot* s = find(L);
    if (!s) return;
    for (Link& l : s->links)
        if (l.ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, l.ref);
    s->links.clear();
    drop(s);
}

bool armed(lua_State* L) {
    const Slot* s = find(L);
    return s && any(*s);
}

bool busy(lua_State* L) {
    const Slot* s = find(L);
    return s && (s->in_cb || s->in_once);
}

void tick(std::uintptr_t module_base) {
    if (g_stop.load()) return;
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_stop.load()) return;
    if (module_base) g_mod = module_base;
    if (g_hold <= 0) return;
    observe();
}

void shutdown() {
    g_stop.store(true);
    std::lock_guard<std::mutex> lock(g_mu);
    g_job = 0;
}

} // namespace cheat::luavm::render_step
