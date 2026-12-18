#include "call_gate.h"
#include "find-dll-cave/find_dll_cave.h"
#include "mark-cfg/mark_cfg.h"
#include "write-protected/write_protected.h"
#include "../core/link.h"
#include "../reflect/reflect.h"
#include "../../memory/asm_loader.h"

#include <windows.h>
#include <cstring>
#include <mutex>

namespace cheat::luavm::gate {
namespace {

constexpr const char* k_stub =
    "db 49 BA\n"
    "imm64 state\n"
    "db F0 49 FF 42 38\n"
    "db 41 83 3A 00\n"
    "jne slow\n"
    "pass:\n"
    "db FF 25 00 00 00 00\n"
    "imm64 orig\n"
    "slow:\n"
    "db 49 8B 42 40\n"
    "db 48 85 C0\n"
    "je take\n"
    "db 65 4C 8B 1C 25 48 00 00 00\n"
    "db 4C 39 D8\n"
    "jne pass\n"
    "take:\n"
    "db B8 01 00 00 00\n"
    "db 45 31 DB\n"
    "db F0 45 0F B1 1A\n"
    "jne pass\n"
    "db 48 81 EC A8 00 00 00\n"
    "db 4C 89 94 24 80 00 00 00\n"
    "db 48 B8\n"
    "imm64 orig\n"
    "db FF D0\n"
    "db 48 89 84 24 88 00 00 00\n"
    "db 0F 11 84 24 90 00 00 00\n"
    "db 4C 8B 94 24 80 00 00 00\n"
    "db 49 8B 42 08\n"
    "db 49 8B 4A 10\n"
    "db 49 8B 52 18\n"
    "db 4D 8B 42 20\n"
    "db 4D 8B 4A 28\n"
    "db 4D 8B 5A 48\n"
    "db 4C 89 5C 24 20\n"
    "db F3 41 0F 7E 42 58\n"
    "db F3 41 0F 7E 4A 58\n"
    "db FF D0\n"
    "db 4C 8B 94 24 80 00 00 00\n"
    "db 49 89 42 30\n"
    "db 66 41 0F D6 42 50\n"
    "db 41 C7 42 04 01 00 00 00\n"
    "db 48 8B 84 24 88 00 00 00\n"
    "db 0F 10 84 24 90 00 00 00\n"
    "db 48 81 C4 A8 00 00 00\n"
    "db C3\n";

constexpr std::uintptr_t st_pending = 0x00;
constexpr std::uintptr_t st_done = 0x04;
constexpr std::uintptr_t st_fn = 0x08;
constexpr std::uintptr_t st_args = 0x10;
constexpr std::uintptr_t st_ret = 0x30;
constexpr std::uintptr_t st_calls = 0x38;
constexpr std::uintptr_t st_a4 = 0x48;
constexpr std::uintptr_t st_fret = 0x50;
constexpr std::uintptr_t st_xmm = 0x58;
constexpr std::uintptr_t st_batch = 0xF0;
constexpr std::uintptr_t st_scratch = 0x100;
constexpr std::size_t k_orig_off = 0x1F;
constexpr DWORD k_timeout = 3000;

// batch(rows, count): row is { fn, a0, a1, a2, a3 }, rows run one after another on the game thread. Sits behind the stub in the same cave.
constexpr std::uint8_t k_batch[] = {
    0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x48, 0x89, 0xD7, 0x48, 0x85, 0xFF, 0x74, 0x1E,
    0x48, 0x8B, 0x06, 0x48, 0x8B, 0x4E, 0x08, 0x48, 0x8B, 0x56, 0x10, 0x4C, 0x8B, 0x46, 0x18, 0x4C, 0x8B, 0x4E, 0x20,
    0xFF, 0xD0, 0x48, 0x83, 0xC6, 0x28, 0x48, 0xFF, 0xCF, 0x75, 0xE2,
    0x48, 0x83, 0xC4, 0x20, 0x5F, 0x5E, 0x5B, 0xC3,
};

const char* const k_names[] = { "FindFirstChild", "GetChildren", "FindFirstChildOfClass", "GetAttribute", "Clone" };
constexpr int k_count = sizeof(k_names) / sizeof(k_names[0]);

struct Gate {
    bool installed = false;
    std::uintptr_t slot = 0;
    std::uintptr_t orig = 0;
    std::uintptr_t stub = 0;
    int cand = 0;
};

Gate g_gate;
std::uintptr_t g_state = 0;
bool g_cold[k_count]{};
const char* g_status = "off";
std::mutex g_mtx;

bool in_text(std::uintptr_t p) {
    std::uintptr_t va = 0;
    std::size_t size = 0;
    return section(".text", va, size) && p >= va && p < va + size;
}

std::uintptr_t unwrap(std::uintptr_t stub) {
    std::uint8_t b[k_orig_off + 8]{};
    if (!plausible(stub) || !io().read_bytes(stub, b, sizeof(b))) return 0;
    static const std::uint8_t jmp[] = { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
    if (b[0] != 0x49 || b[1] != 0xBA || std::memcmp(b + k_orig_off - sizeof(jmp), jmp, sizeof(jmp)) != 0) return 0;
    std::uintptr_t orig = 0;
    std::memcpy(&orig, b + k_orig_off, 8);
    return in_text(orig) ? orig : 0;
}

bool install() {
    if (!open()) { g_status = "no process"; return false; }
    if (!g_state) {
        g_state = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, page_size(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_state) { g_status = "state"; return false; }
    }
    struct Hit { int index; std::uintptr_t slot; std::uintptr_t fn; bool ours; };
    Hit hits[k_count];
    int n = 0;
    int pick = -1;
    std::uintptr_t slots[k_count]{};
    reflect::bound_slots(k_names, k_count, slots);
    for (int i = 0; i < k_count; ++i) {
        if (g_cold[i]) continue;
        const std::uintptr_t slot = slots[i];
        std::uintptr_t fn = 0;
        if (!slot || !io().read(slot, fn)) continue;
        const std::uintptr_t orig = unwrap(fn);
        const bool ours = orig != 0;
        if (ours) fn = orig;
        else if (!in_text(fn)) continue;
        hits[n] = { i, slot, fn, ours };
        if (pick < 0) pick = n;
        ++n;
    }
    if (pick < 0) {
        for (bool& c : g_cold) c = false;
        g_status = "no slot";
        return false;
    }
    for (int k = 0; k < n; ++k)
        if (hits[k].ours && k != pick) write_protected(hits[k].slot, &hits[k].fn, sizeof(hits[k].fn));
    auto code = memory::load_asm(k_stub, { { "state", g_state }, { "orig", hits[pick].fn } });
    if (code.empty()) { g_status = "asm"; return false; }
    const std::size_t batch_at = (code.size() + 0xF) & ~std::size_t(0xF);
    code.resize(batch_at, 0xCC);
    code.insert(code.end(), std::begin(k_batch), std::end(k_batch));
    const std::uintptr_t cave = find_dll_cave(code.size());
    if (!cave) { g_status = "cave"; return false; }
    if (!write_protected(cave, code.data(), code.size())) { g_status = "cave write"; return false; }
    FlushInstructionCache(io().handle(), (void*)cave, code.size());
    mark_cfg(cave);
    const std::uintptr_t entry = cave + batch_at;
    io().write_bytes(g_state + st_batch, &entry, sizeof(entry));
    const std::uint32_t zero = 0;
    io().write_bytes(g_state + st_pending, &zero, sizeof(zero));
    std::uintptr_t check = 0;
    if (!write_protected(hits[pick].slot, &cave, sizeof(cave)) || !io().read(hits[pick].slot, check) || check != cave) { g_status = "slot write"; return false; }
    g_gate = { true, hits[pick].slot, hits[pick].fn, cave, hits[pick].index };
    g_status = "ready";
    return true;
}

void drop() {
    if (!g_gate.installed) return;
    std::uintptr_t cur = 0;
    if (io().read(g_gate.slot, cur) && cur == g_gate.stub) write_protected(g_gate.slot, &g_gate.orig, sizeof(g_gate.orig));
    const std::uint32_t zero = 0;
    io().write_bytes(g_state + st_pending, &zero, sizeof(zero));
    g_gate = {};
}

bool invoke(std::uint64_t fn, const std::uint64_t (&args)[4], std::uint64_t a4, std::uint64_t* ret, std::uint64_t* fret, const std::uint64_t* xmm, bool& cold) {
    std::uint64_t calls_before = 0;
    io().read(g_state + st_calls, calls_before);
    const std::uint32_t zero = 0;
    const std::uint32_t one = 1;
    const std::uint64_t zero64 = 0;
    io().write_bytes(g_state + st_done, &zero, sizeof(zero));
    io().write_bytes(g_state + st_ret, &zero64, sizeof(zero64));
    io().write_bytes(g_state + st_fn, &fn, sizeof(fn));
    io().write_bytes(g_state + st_args, args, sizeof(args));
    io().write_bytes(g_state + st_a4, &a4, sizeof(a4));
    const std::uint64_t bits = xmm ? *xmm : 0;
    io().write_bytes(g_state + st_xmm, &bits, sizeof(bits));
    io().write_bytes(g_state + st_pending, &one, sizeof(one));
    const DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < k_timeout) {
        std::uint32_t done = 0;
        io().read(g_state + st_done, done);
        if (done == 1) {
            if (ret) io().read(g_state + st_ret, *ret);
            if (fret) io().read(g_state + st_fret, *fret);
            return true;
        }
        Sleep(1);
    }
    io().write_bytes(g_state + st_pending, &zero, sizeof(zero));
    std::uint64_t calls_after = 0;
    io().read(g_state + st_calls, calls_after);
    cold = calls_after == calls_before;
    return false;
}

} // namespace

bool call(std::uintptr_t fn, std::uint64_t a0, std::uint64_t a1, std::uint64_t a2, std::uint64_t a3, std::uint64_t* ret, std::uint64_t a4, std::uint64_t* fret, const std::uint64_t* xmm) {
    std::lock_guard<std::mutex> lock(g_mtx);
    const std::uint64_t args[4] = { a0, a1, a2, a3 };
    for (int tries = 0; tries < k_count; ++tries) {
        if (!g_gate.installed && !install()) return false;
        bool cold = false;
        if (invoke(fn, args, a4, ret, fret, xmm, cold)) return true;
        g_status = "timeout";
        if (!cold) return false;
        g_cold[g_gate.cand] = true;
        drop();
        Sleep(15);
    }
    return false;
}

bool ready() {
    std::lock_guard<std::mutex> lock(g_mtx);
    return g_gate.installed || install();
}

std::uintptr_t arena(std::size_t size) {
    static std::mutex m;
    static std::uintptr_t cur = 0;
    static std::uintptr_t end = 0;
    std::lock_guard<std::mutex> lock(m);
    size = (size + 15) & ~std::size_t(15);
    if (!open()) return 0;
    if (cur + size > end) {
        const std::size_t chunk = size > 0x40000 ? size : 0x40000;
        cur = (std::uintptr_t)VirtualAllocEx(io().handle(), nullptr, chunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!cur) return 0;
        end = cur + chunk;
    }
    const std::uintptr_t out = cur;
    cur += size;
    return out;
}

std::uintptr_t scratch() { return g_state ? g_state + st_scratch : 0; }

std::mutex& scratch_lock() {
    static std::mutex m;
    return m;
}

void remove() {
    std::lock_guard<std::mutex> lock(g_mtx);
    drop();
    g_status = "off";
}

const char* status() { return g_status; }
} // namespace cheat::luavm::gate
