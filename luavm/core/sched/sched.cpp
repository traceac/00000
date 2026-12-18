#include "sched.h"
#include "../vm.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <chrono>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace cheat::luavm::sched {
namespace {
struct Job {
    lua_State* co = nullptr;
    int ref = LUA_NOREF;
    long long due = 0;
    int nargs = 0;
    bool started = false;
};

thread_local std::vector<Job> g_jobs;
thread_local int g_pumping = 0;
thread_local lua_State* g_owner = nullptr;

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

double unix_sec() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void resume_job(lua_State* from, Job& job) {
    int nres = 0;
    const int st = lua_resume(job.co, from, job.started ? 0 : job.nargs, &nres);
    job.started = true;
    job.nargs = 0;
    if (st == LUA_YIELD) {
        double sec = 0;
        if (nres > 0 && lua_isnumber(job.co, -1)) sec = lua_tonumber(job.co, -1);
        if (nres > 0) lua_pop(job.co, nres);
        if (sec < 0) sec = 0;
        job.due = now_ms() + (long long)(sec * 1000.0);
        return;
    }
    if (st != LUA_OK) {
        std::size_t len = 0;
        const char* msg = luaL_tolstring(job.co, -1, &len);
        cheat::luavm::log(cheat::luavm::Level::err, std::string("[task] ") + std::string(msg, len));
        lua_pop(job.co, 1);
    } else if (nres > 0) lua_pop(job.co, nres);
    luaL_unref(from, LUA_REGISTRYINDEX, job.ref);
    job.ref = LUA_NOREF;
    job.co = nullptr;
}

int make(lua_State* L, long long due, bool now) {
    const int n = lua_gettop(L);
    if (n < 1 || !lua_isfunction(L, 1)) return luaL_error(L, "task expects a function");
    lua_State* co = lua_newthread(L);
    lua_insert(L, 1);
    lua_xmove(L, co, n);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    Job job;
    job.co = co;
    job.ref = ref;
    job.due = due;
    job.nargs = n - 1;
    job.started = false;
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    if (now) resume_job(L, job);
    if (job.co) g_jobs.push_back(job);
    return 1;
}

int spawn(lua_State* L) { return make(L, now_ms(), true); }
int defer(lua_State* L) { return make(L, now_ms(), false); }

int delay(lua_State* L) {
    const double sec = luaL_checknumber(L, 1);
    lua_remove(L, 1);
    return make(L, now_ms() + (long long)(sec * 1000.0), false);
}

int cancel(lua_State* L) {
    lua_State* co = lua_tothread(L, 1);
    if (!co) return 0;
    for (Job& job : g_jobs) {
        if (job.co != co) continue;
        luaL_unref(L, LUA_REGISTRYINDEX, job.ref);
        job.ref = LUA_NOREF;
        job.co = nullptr;
        break;
    }
    return 0;
}

int l_tick(lua_State* L) {
    lua_pushnumber(L, unix_sec());
    return 1;
}

int l_time(lua_State* L) {
    static const long long start = now_ms();
    lua_pushnumber(L, (now_ms() - start) / 1000.0);
    return 1;
}

int l_clock(lua_State* L) {
    lua_pushnumber(L, (double)std::clock() / CLOCKS_PER_SEC);
    return 1;
}

int l_ostime(lua_State* L) {
    lua_pushinteger(L, (lua_Integer)std::time(nullptr));
    return 1;
}

int l_date(lua_State* L) {
    const char* fmt = luaL_optstring(L, 1, "%c");
    const std::time_t t = lua_isnoneornil(L, 2) ? std::time(nullptr) : (std::time_t)luaL_checkinteger(L, 2);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[128];
    if (std::strftime(buf, sizeof(buf), fmt, &tm) == 0) lua_pushstring(L, "");
    else lua_pushstring(L, buf);
    return 1;
}

int l_diff(lua_State* L) {
    lua_pushnumber(L, luaL_checknumber(L, 1) - luaL_checknumber(L, 2));
    return 1;
}
} // namespace

void open(lua_State* L) {
    g_owner = L;
    lua_pushcfunction(L, l_tick);
    lua_setglobal(L, "tick");
    lua_pushcfunction(L, l_time);
    lua_setglobal(L, "time");
    lua_getglobal(L, "os");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "os");
    }
    lua_pushcfunction(L, l_clock);
    lua_setfield(L, -2, "clock");
    lua_pushcfunction(L, l_ostime);
    lua_setfield(L, -2, "time");
    lua_pushcfunction(L, l_date);
    lua_setfield(L, -2, "date");
    lua_pushcfunction(L, l_diff);
    lua_setfield(L, -2, "difftime");
    lua_pop(L, 1);
    lua_getglobal(L, "task");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "task");
    }
    lua_pushcfunction(L, spawn);
    lua_setfield(L, -2, "spawn");
    lua_pushcfunction(L, defer);
    lua_setfield(L, -2, "defer");
    lua_pushcfunction(L, delay);
    lua_setfield(L, -2, "delay");
    lua_pushcfunction(L, cancel);
    lua_setfield(L, -2, "cancel");
    lua_pop(L, 1);
}

void pump(lua_State* L) {
    if (g_pumping || L != g_owner) return;
    ++g_pumping;
    const long long now = now_ms();
    for (std::size_t i = 0; i < g_jobs.size(); ++i) {
        Job& job = g_jobs[i];
        if (!job.co || job.due > now) continue;
        resume_job(L, job);
    }
    std::vector<Job> left;
    for (const Job& job : g_jobs)
        if (job.co) left.push_back(job);
    g_jobs.swap(left);
    --g_pumping;
}

bool yield_wait(lua_State* L, double seconds) {
    if (L == g_owner || !lua_isyieldable(L)) return false;
    lua_pushnumber(L, seconds);
    return true;
}

void release(lua_State* L) {
    if (L != g_owner) return;
    for (Job& job : g_jobs)
        if (job.ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, job.ref);
    g_jobs.clear();
    g_owner = nullptr;
}
} // namespace cheat::luavm::sched
