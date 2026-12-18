#include "fire_touch.h"
#include "../instance.h"
#include "../object.h"
#include "../../core/link.h"
#include "../../gate/call_gate.h"
#include "../../../offsets/offsets.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cheat::luavm::game {
int fire_touch(lua_State* L) {
    std::uint64_t a = 0;
    std::uint64_t b = 0;
    if (!read_instance(L, 1, a) || !read_instance(L, 2, b) || !a || !b) return luaL_error(L, "firetouchinterest expects two parts");
    const int kind = lua_type(L, 3);
    const bool full = kind == LUA_TNIL || kind == LUA_TNONE;
    const bool stop = kind == LUA_TBOOLEAN ? lua_toboolean(L, 3) != 0 : lua_tointeger(L, 3) != 0;
    auto child = [](std::uint64_t parent, const char* name) -> std::uint64_t {
        std::vector<std::uint64_t> kids;
        std::string text;
        if (!children(parent, kids)) return 0;
        for (std::uint64_t kid : kids)
            if (read_name(kid, text) && text == name) return kid;
        return 0;
    };
    const std::uint64_t rep = child(child(datamodel(), "NetworkClient"), "ClientReplicator");
    if (!rep) return luaL_error(L, "firetouchinterest: no ClientReplicator");
    if (!gate::ready()) return luaL_error(L, "firetouchinterest: gate %s", gate::status());
    const std::uintptr_t arena = module() + Offsets::Alloc::DefaultArena;
    std::uint64_t vtable = 0;
    std::uint64_t alloc = 0;
    std::uint32_t step = 0;
    io().read(arena, vtable);
    io().read(vtable + 8, alloc);
    io().read(rep + Offsets::TouchSend::Step, step);
    ++step;
    std::lock_guard<std::mutex> lock(gate::scratch_lock());
    const std::uintptr_t s = gate::scratch();
    // the push routine reaches the replicator through the peer, its manager and the list
    const std::uintptr_t mgr = s + 0x40;
    const std::uintptr_t list = mgr + Offsets::TouchSend::Replicators + 8;
    const std::uintptr_t clo = list + 8;
    const std::uintptr_t flag = clo + 0x20;
    const std::uintptr_t map = flag + 8;
    const std::uintptr_t out = map + 0x40;
    if (!io().write_bytes(s + Offsets::TouchSend::Peer, &mgr, 8) || !io().write_bytes(mgr + Offsets::TouchSend::Replicators, &list, 8) || !io().write_bytes(list, &rep, 8))
        return luaL_error(L, "firetouchinterest failed: %s", gate::status());
    // wire states: 1 begins the touch, 3 ends it
    auto send = [&](std::uint8_t state) {
        std::uint64_t ctrl_a = 0;
        std::uint64_t ctrl_b = 0;
        std::uint64_t data = 0;
        std::uint64_t ret = 0;
        std::uint64_t batch[2]{};
        io().read(a + Offsets::Instance::Ctrl, ctrl_a);
        io().read(b + Offsets::Instance::Ctrl, ctrl_b);
        if (!gate::call(alloc, arena, 40, 8, 0, &data) || !data) return false;
        if (ctrl_a && !gate::call(module() + Offsets::Alloc::SharedAddRef, ctrl_a, 0, 0, 0, &ret)) return false;
        if (ctrl_b && !gate::call(module() + Offsets::Alloc::SharedAddRef, ctrl_b, 0, 0, 0, &ret)) return false;
        std::uint8_t entry[40]{};
        const std::uint64_t key[4] = { a, ctrl_a, b, ctrl_b };
        std::memcpy(entry, key, sizeof(key));
        entry[32] = state;
        entry[33] = 1;
        std::memcpy(entry + 36, &step, sizeof(step));
        const std::uint64_t table[8] = { data, data + 40, data + 40, 1, 0, 0, 0, 0 };
        if (!io().write_bytes(data, entry, sizeof(entry)) || !io().write_bytes(map, table, sizeof(table))) return false;
        if (!gate::call(module() + Offsets::TouchSend::Make, out, map, 0, 0, &ret) || !io().read_bytes(out, batch, sizeof(batch))) return false;
        const std::uint64_t closure[4] = { s, batch[0], batch[1], flag };
        if (!io().write_bytes(clo, closure, sizeof(closure)) || !gate::call(module() + Offsets::TouchSend::Push, clo, 0, 0, 0, &ret)) return false;
        return gate::call(module() + Offsets::Alloc::SharedRelease, batch[1], 0, 0, 0, &ret);
    };
    const bool ok = full ? send(1) && send(3) : send(stop ? 3 : 1);
    if (!ok) return luaL_error(L, "firetouchinterest failed: %s", gate::status());
    return 0;
}
} // namespace cheat::luavm::game
