#include "vm.h"
#include "link.h"
#include "../draw/draw.h"
#include "../game/cframe/cframe.h"
#include "../game/instance.h"
#include "../game/render-step/render_step.h"
#include "../game/signal/signal.h"
#include "../game/typed-call/typed_call.h"
#include "../game/remote-spy/remote_spy.h"
#include "sched/sched.h"
#include "../fs/fs.h"
#include "../input/input.h"
#include "../net/net.h"
#include "../game/types.h"
#include "../game/vector.h"
#include "../compat/compat.h"
#include "../gate/call_gate.h"
#include "../gc/gc.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include <windows.h>
#include <atomic>
#include <chrono>
#include <csetjmp>
#include <memory>
#include <mutex>
#include <thread>

namespace cheat::luavm {
namespace {
constexpr long long k_grace_ms = 1500;

struct Script {
    int id = 0;
    std::string name;
    long long started = 0;
    std::atomic<long long> killed{ 0 };
    std::atomic_bool done{ false };
    std::thread thread;
    std::jmp_buf jump;
};

std::mutex g_mutex;
std::vector<Line> g_lines;
std::size_t g_epoch = 0;
std::mutex g_list;
std::vector<std::unique_ptr<Script>> g_scripts;
int g_next = 0;
thread_local Script* t_self = nullptr;

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void mark_killed(Script& s) {
    long long none = 0;
    s.killed.compare_exchange_strong(none, now_ms());
}

void check_kill(lua_State* L) {
    const long long at = t_self->killed;
    if (!at) return;
    if (now_ms() - at > k_grace_ms) std::longjmp(t_self->jump, 1);
    luaL_error(L, "unhooked");
}

bool script_dead() { return t_self && t_self->killed.load() != 0; }

void hook(lua_State* L, lua_Debug*) {
    check_kill(L);
    render_step::poll(L);
    sched::pump(L);
}

std::string tag() { return "[" + std::to_string(t_self->id) + "] "; }

int print_to(lua_State* L, Level level) {
    std::string text = tag();
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        std::size_t len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (i > 1) text += '\t';
        text.append(s, len);
        lua_pop(L, 1);
    }
    log(level, text);
    return 0;
}

int l_print(lua_State* L) { return print_to(L, Level::out); }

int l_warn(lua_State* L) { return print_to(L, Level::warn); }

int l_wait(lua_State* L) {
    render_step::flush(L);
    const double sec = luaL_optnumber(L, 1, 0.03);
    if (sched::yield_wait(L, sec)) return lua_yield(L, 1);
    const DWORD end = GetTickCount() + (DWORD)(sec > 0 ? sec * 1000.0 : 0);
    while (GetTickCount() < end) {
        check_kill(L);
        game::signal::poll(L);
        sched::pump(L);
        if (render_step::armed(L)) {
            if (!render_step::once(L)) break;
        } else {
            Sleep(1);
        }
    }
    check_kill(L);
    lua_pushnumber(L, sec);
    return 1;
}

int run_chunk(lua_State* L, const std::string& source) {
    if (setjmp(t_self->jump) != 0) return 2;
    if (luaL_loadbufferx(L, source.data(), source.size(), "=script", "t") != LUA_OK) return 1;
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) return 1;
    while (!script_dead() && render_step::armed(L))
        if (!render_step::once(L)) break;
    return 0;
}

void execute(const std::string& source, bool attached) {
    lua_State* L = luaL_newstate();
    if (!L) {
        log(Level::err, tag() + "lua: out of memory");
        return;
    }
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_COLIBNAME, luaopen_coroutine, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 6);
    lua_pushcfunction(L, l_print);
    lua_setglobal(L, "print");
    lua_pushcfunction(L, l_warn);
    lua_setglobal(L, "warn");
    lua_pushcfunction(L, l_wait);
    lua_setglobal(L, "wait");
    lua_createtable(L, 0, 1);
    lua_pushcfunction(L, l_wait);
    lua_setfield(L, -2, "wait");
    lua_setglobal(L, "task");
    compat::open(L);
    sched::open(L);
    fs::open(L);
    input::open(L);
    net::open(L);
    game::open_vector(L);
    game::open_cframe(L);
    game::open_types(L);
    draw::open(L);
    if (!attached) {
        log(Level::warn, tag() + "RobloxPlayerBeta.exe not found");
    } else {
        game::open(L);
        gc::open(L);
        game::spy::open(L);
    }
    render_step::bind(script_dead);
    lua_sethook(L, hook, LUA_MASKCOUNT, 2000);
    const int rc = run_chunk(L, source);
    render_step::release(L);
    if (rc == 2 || (rc == 1 && t_self->killed)) {
    game::signal::release(L);
    game::typed::release(L);
    sched::release(L);
        log(Level::warn, tag() + "unhooked");
    } else if (rc == 1) {
        std::size_t len = 0;
        const char* msg = luaL_tolstring(L, -1, &len);
        log(Level::err, tag() + std::string(msg, len));
        lua_pop(L, 1);
    }
    draw::release(t_self->id);
    lua_close(L);
}

std::string title(const std::string& source) {
    std::size_t i = 0;
    while (i < source.size() && (source[i] == ' ' || source[i] == '\t' || source[i] == '\r' || source[i] == '\n')) ++i;
    std::size_t e = source.find('\n', i);
    std::string line = source.substr(i, e == std::string::npos ? std::string::npos : e - i);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    if (line.compare(0, 2, "--") == 0) {
        line.erase(0, 2);
        while (!line.empty() && (line[0] == '-' || line[0] == ' ' || line[0] == '[')) line.erase(0, 1);
    }
    if (line.empty()) return "script";
    if (line.size() > 40) {
        std::size_t cut = 40;
        while (cut > 0 && ((unsigned char)line[cut] & 0xC0) == 0x80) --cut;
        line.resize(cut);
        line += "...";
    }
    return line;
}

void reap() {
    for (auto it = g_scripts.begin(); it != g_scripts.end();) {
        if (!(*it)->done) {
            ++it;
            continue;
        }
        (*it)->thread.join();
        it = g_scripts.erase(it);
    }
}
} // namespace

bool stopping() { return script_dead(); }

int run(const std::string& source) {
    const bool attached = open();
    auto script = std::make_unique<Script>();
    script->name = title(source);
    script->started = now_ms();
    Script* self = script.get();
    std::lock_guard<std::mutex> lock(g_list);
    reap();
    script->id = ++g_next;
    const int id = script->id;
    script->thread = std::thread([self, source, attached] {
        t_self = self;
        execute(source, attached);
        self->done = true;
    });
    g_scripts.push_back(std::move(script));
    return id;
}

int current() { return t_self ? t_self->id : 0; }

std::vector<ScriptInfo> scripts() {
    std::lock_guard<std::mutex> lock(g_list);
    reap();
    const long long now = now_ms();
    std::vector<ScriptInfo> out;
    for (const auto& s : g_scripts) out.push_back({ s->id, s->name, (unsigned)((now - s->started) / 1000), s->killed != 0 });
    return out;
}

void kill(int id) {
    std::lock_guard<std::mutex> lock(g_list);
    for (const auto& s : g_scripts)
        if (s->id == id) mark_killed(*s);
}

void kill_all() {
    std::lock_guard<std::mutex> lock(g_list);
    for (const auto& s : g_scripts) mark_killed(*s);
}

void stop() {
    std::vector<std::unique_ptr<Script>> all;
    {
        std::lock_guard<std::mutex> lock(g_list);
        all.swap(g_scripts);
    }
    for (const auto& s : all) mark_killed(*s);
    for (const auto& s : all)
        if (s->thread.joinable()) s->thread.join();
    render_step::shutdown();
    game::signal::shutdown();
    game::typed::shutdown();
    game::spy::shutdown();
}

void log(Level level, const std::string& text) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lines.push_back({ level, text });
}

void clear_log() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lines.clear();
    ++g_epoch;
}

std::vector<Line> lines() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_lines;
}

LogView log_view() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return { g_epoch, g_lines.size() };
}

std::vector<Line> lines_from(std::size_t first) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (first >= g_lines.size()) return {};
    return std::vector<Line>(g_lines.begin() + (std::ptrdiff_t)first, g_lines.end());
}
} // namespace cheat::luavm
