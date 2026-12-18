#include "index_hook.h"

#include "../core/link.h"
#include "../core/vm.h"
#include "../gate/mark-cfg/mark_cfg.h"
#include "../gate/write-protected/write_protected.h"
#include "../../offsets/offsets.h"

#include <windows.h>

#include <cstring>
#include <vector>

namespace cheat::luavm::game {
namespace {

constexpr std::size_t k_data = 0x100;
constexpr std::size_t k_cave = 0x140;
constexpr std::size_t k_steal = 15;

struct Hit {
    std::uintptr_t fn = 0;
    std::uintptr_t acc = 0;
};

std::uintptr_t u64_at(const std::uint8_t* b, std::size_t o) {
    std::uintptr_t v = 0;
    std::memcpy(&v, b + o, 8);
    return v;
}

bool class_name(std::uintptr_t inst, std::string& out) {
    std::uintptr_t desc = 0;
    std::uintptr_t name = 0;
    if (!io().read(inst + Offsets::Instance::ClassDescriptor, desc) || !plausible(desc)) return false;
    if (!io().read(desc + Offsets::Instance::ClassName, name) || !plausible(name)) return false;
    return read_string(name, out);
}

std::uintptr_t instance_descriptor() {
    const std::uintptr_t dm = datamodel();
    std::uintptr_t cur = 0;
    if (!dm || !io().read(dm + Offsets::Instance::ClassDescriptor, cur) || !plausible(cur)) return 0;
    for (int i = 0; i < 8 && plausible(cur); ++i) {
        std::uintptr_t name = 0;
        std::string text;
        if (io().read(cur + Offsets::Instance::ClassName, name) && read_string(name, text) && text == "Instance") return cur;
        std::uintptr_t base = 0;
        if (!io().read(cur + Offsets::Reflection::ClassBase, base)) return 0;
        cur = base;
    }
    return 0;
}

std::uintptr_t name_descriptor(std::uintptr_t owner) {
    std::uintptr_t va = 0;
    std::size_t size = 0;
    if (!section(".data", va, size) || !size) return 0;
    const std::uint64_t needle = owner;
    std::vector<std::uint8_t> buf(0x100000);
    for (std::size_t off = 0; off < size; off += buf.size()) {
        const std::size_t n = size - off < buf.size() ? size - off : buf.size();
        if (!io().read_bytes(va + off, buf.data(), n)) continue;
        for (std::size_t i = 0; i + 8 <= n; i += 8) {
            if (u64_at(buf.data(), i) != needle) continue;
            if (off + i < 0x30) continue;
            const std::uintptr_t desc = va + off + i - 0x30;
            std::uintptr_t label = 0;
            std::string text;
            if (!io().read(desc + Offsets::Reflection::DescName, label) || !read_string(label, text) || text != "Name") continue;
            return desc;
        }
    }
    return 0;
}

bool find_getter(Hit& hit) {
    const std::uintptr_t owner = instance_descriptor();
    const std::uintptr_t desc = owner ? name_descriptor(owner) : 0;
    std::uintptr_t acc = 0;
    std::uintptr_t vt = 0;
    std::uintptr_t fn = 0;
    if (!desc || !io().read(desc + Offsets::Reflection::PropAccessor, acc) || !plausible(acc)) return false;
    if (!io().read(acc, vt) || !plausible(vt)) return false;
    if (!io().read(vt + 3 * 8, fn) || !plausible(fn)) return false;
    std::uint8_t sig[2]{};
    if (!io().read_bytes(fn, sig, 2)) return false;
    const bool fresh = sig[0] == 0x40 && sig[1] == 0x53;
    const bool ours = sig[0] == 0xFF && sig[1] == 0x25;
    if (!fresh && !ours) return false;
    hit.fn = fn;
    hit.acc = acc;
    return true;
}

std::uintptr_t find_local_player() {
    const std::uintptr_t dm = datamodel();
    if (!dm) return 0;
    std::uintptr_t kids = 0;
    if (!io().read(dm + Offsets::Instance::ChildrenStart, kids) || !plausible(kids)) return 0;
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    if (!io().read(kids, begin) || !io().read(kids + Offsets::Instance::ChildrenEnd, end)) return 0;
    if (!plausible(begin) || end <= begin || end - begin > 0x4000) return 0;
    const std::size_t n = (end - begin) / Offsets::Instance::ChildrenStride;
    for (std::size_t i = 0; i < n; ++i) {
        std::uintptr_t child = 0;
        std::string name;
        if (!io().read(begin + i * Offsets::Instance::ChildrenStride, child) || !class_name(child, name) || name != "Players") continue;
        std::uintptr_t player = 0;
        if (!io().read(child + Offsets::Players::LocalPlayer, player) || !plausible(player)) return 0;
        return player;
    }
    return 0;
}

void put_u32(std::vector<std::uint8_t>& c, std::size_t at, std::int32_t v) {
    std::memcpy(c.data() + at, &v, 4);
}

void rip(std::vector<std::uint8_t>& c, const std::uint8_t* op, std::size_t n, std::size_t target, std::size_t extra) {
    const std::size_t disp = c.size() + n;
    c.insert(c.end(), op, op + n);
    c.insert(c.end(), 4, 0);
    c.insert(c.end(), extra, 0);
    put_u32(c, disp, (std::int32_t)(target - c.size()));
}

std::vector<std::uint8_t> build(const std::uint8_t* stolen, std::uintptr_t back) {
    std::vector<std::uint8_t> c;
    c.reserve(k_cave);
    const std::uint8_t cmp_rcx[] = { 0x48, 0x3B, 0x0D };
    const std::uint8_t cmp_r8[] = { 0x4C, 0x3B, 0x05 };
    const std::uint8_t cmp_on[] = { 0x83, 0x3D };
    rip(c, cmp_rcx, 3, k_data + 0, 0);
    const std::size_t j1 = c.size();
    c.insert(c.end(), { 0x0F, 0x85, 0, 0, 0, 0 });
    rip(c, cmp_r8, 3, k_data + 8, 0);
    const std::size_t j2 = c.size();
    c.insert(c.end(), { 0x0F, 0x85, 0, 0, 0, 0 });
    rip(c, cmp_on, 2, k_data + 16, 1);
    c.back() = 1;
    const std::size_t j3 = c.size();
    c.insert(c.end(), { 0x0F, 0x85, 0, 0, 0, 0 });
    const std::size_t call = c.size();
    c.insert(c.end(), { 0xE8, 0, 0, 0, 0 });
    const std::uint8_t patch[] = {
        0x50,
        0x48, 0x8B, 0x48, 0x18,
        0x48, 0x83, 0xF9, 0x10,
        0x48, 0x89, 0xC1,
        0x72, 0x03,
        0x48, 0x8B, 0x08,
    };
    c.insert(c.end(), patch, patch + sizeof(patch));
    const std::uint8_t mov_rdx[] = { 0x48, 0x8B, 0x15 };
    const std::uint8_t mov_edxa[] = { 0x8B, 0x15 };
    rip(c, mov_rdx, 3, k_data + 24, 0);
    c.insert(c.end(), { 0x48, 0x89, 0x11 });
    rip(c, mov_edxa, 2, k_data + 32, 0);
    c.insert(c.end(), { 0x89, 0x51, 0x08 });
    rip(c, mov_edxa, 2, k_data + 20, 0);
    c.insert(c.end(), { 0x48, 0x89, 0x50, 0x10, 0x58, 0xC3 });
    const std::size_t skip = c.size();
    c.insert(c.end(), stolen, stolen + k_steal);
    c.insert(c.end(), { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });
    c.insert(c.end(), 8, 0);
    std::memcpy(c.data() + c.size() - 8, &back, 8);
    auto rel = [&](std::size_t at) { put_u32(c, at + 2, (std::int32_t)(skip - (at + 6))); };
    rel(j1);
    rel(j2);
    rel(j3);
    put_u32(c, call + 1, (std::int32_t)(skip - (call + 5)));
    c.resize(k_cave, 0xCC);
    return c;
}

std::uintptr_t g_cave = 0;
std::uintptr_t g_fn = 0;
const char* g_why = "install";

bool install(const Hit& hit) {
    if (g_cave && g_fn == hit.fn) return true;
    std::uint8_t head[k_steal]{};
    if (!io().read_bytes(hit.fn, head, k_steal)) { g_why = "read getter"; return false; }
    if (head[0] == 0xFF && head[1] == 0x25) {
        std::uintptr_t cave = 0;
        if (!io().read(hit.fn + 6, cave) || !plausible(cave)) { g_why = "cave ptr"; return false; }
        g_cave = cave;
        g_fn = hit.fn;
        return true;
    }
    if (head[0] != 0x40 || head[1] != 0x53) { g_why = "getter sig"; return false; }
    const std::vector<std::uint8_t> stub = build(head, hit.fn + k_steal);
    const std::uintptr_t cave = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, stub.size(), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!cave) { g_why = "alloc"; return false; }
    if (!io().write_bytes(cave, stub.data(), stub.size())) {
        VirtualFreeEx(io().handle(), (void*)cave, 0, MEM_RELEASE);
        g_why = "stub write";
        return false;
    }
    FlushInstructionCache(io().handle(), (void*)cave, stub.size());
    if (!gate::mark_cfg(cave)) {
        VirtualFreeEx(io().handle(), (void*)cave, 0, MEM_RELEASE);
        g_why = "cfg";
        return false;
    }
    std::uint8_t jmp[k_steal];
    std::memset(jmp, 0x90, sizeof(jmp));
    jmp[0] = 0xFF;
    jmp[1] = 0x25;
    jmp[2] = jmp[3] = jmp[4] = jmp[5] = 0;
    std::memcpy(jmp + 6, &cave, 8);
    if (!gate::write_protected(hit.fn, jmp, sizeof(jmp))) {
        VirtualFreeEx(io().handle(), (void*)cave, 0, MEM_RELEASE);
        g_why = "jmp";
        return false;
    }
    g_cave = cave;
    g_fn = hit.fn;
    std::uint64_t acc = hit.acc;
    if (!gate::write_protected(cave + k_data, &acc, 8)) { g_why = "acc"; return false; }
    return true;
}

} // namespace

std::uint64_t local_player() { return find_local_player(); }

bool arm_name_hook(std::uint64_t player, const std::string& text) {
    const bool up = open();
    if (!up || !player || text.empty() || text.size() > 15) {
        const char* why = !up ? "no process" : !player ? "no player" : "bad text";
        log(Level::err, std::string("[name] ") + why);
        return false;
    }
    bool hooked = false;
    Hit hit;
    if (!find_getter(hit)) log(Level::err, "[name] no getter");
    else if (!install(hit)) log(Level::err, std::string("[name] ") + g_why);
    else {
        std::uint8_t block[48]{};
        std::uint64_t acc = hit.acc;
        std::uint32_t len = (std::uint32_t)text.size();
        std::uint32_t off = 0;
        std::memcpy(block, &acc, 8);
        std::memcpy(block + 8, &player, 8);
        std::memcpy(block + 16, &off, 4);
        std::memcpy(block + 20, &len, 4);
        std::memcpy(block + 24, text.data(), text.size());
        if (!gate::write_protected(g_cave + k_data, block, sizeof(block))) log(Level::err, "[name] data");
        else {
            const std::uint32_t on = 1;
            if (!gate::write_protected(g_cave + k_data + 16, &on, 4)) log(Level::err, "[name] enable");
            else hooked = true;
        }
    }
    std::uintptr_t container = 0;
    bool named = false;
    if (io().read(player + Offsets::Instance::NameContainer, container) && plausible(container)) {
        const std::uintptr_t field = container + Offsets::Instance::Name;
        char buf[16]{};
        std::memcpy(buf, text.data(), text.size());
        const std::uint64_t len = text.size();
        const std::uint64_t cap = 15;
        named = io().write_bytes(field, buf, sizeof(buf)) && io().write_bytes(field + 0x10, &len, 8) && io().write_bytes(field + 0x18, &cap, 8);
    }
    if (!named) log(Level::err, "[name] name container");
    return hooked || named;
}
} // namespace cheat::luavm::game
