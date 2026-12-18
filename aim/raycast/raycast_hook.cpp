#include "raycast_hook.h"
#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"

#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace cheat::raycast {
namespace {

constexpr std::size_t k_cave = 0x200;

#pragma pack(push, 4)
struct State {
    std::uint32_t active = 0;
    std::uint32_t reserved = 0;
    float target_x = 0.f;
    float target_y = 0.f;
    float target_z = 0.f;
    float scale = 1.15f;
    std::uint64_t calls = 0;
    float cam_x = 0.f;
    float cam_y = 0.f;
    float cam_z = 0.f;
};
#pragma pack(pop)

static_assert(offsetof(State, active) == 0x00);
static_assert(offsetof(State, target_x) == 0x08);
static_assert(offsetof(State, calls) == 0x18);
static_assert(offsetof(State, cam_x) == 0x20);

struct Hook {
    std::uintptr_t thunk = 0;
    std::uintptr_t state = 0;
    std::uintptr_t original = 0;
    std::uintptr_t module = 0;
    bool installed = false;
};

Hook g_hook{};
const char* g_status = "off";

bool ok_addr(std::uintptr_t a) {
    return a >= 0x10000ull && a < 0x00007FFFFFFFFFFFull;
}

std::size_t page_sz() {
    static std::size_t p = 0;
    if (!p) {
        SYSTEM_INFO i{};
        GetSystemInfo(&i);
        p = i.dwPageSize ? (std::size_t)i.dwPageSize : 0x1000u;
    }
    return p;
}

bool exec_prot(DWORD p) {
    const DWORD x = p & 0xFF;
    return x == PAGE_EXECUTE || x == PAGE_EXECUTE_READ || x == PAGE_EXECUTE_READWRITE || x == PAGE_EXECUTE_WRITECOPY;
}

bool region_exec(memory::ProcessReader& io, std::uintptr_t a) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQueryEx(io.handle(), (void*)a, &mbi, sizeof(mbi))) return false;
    return mbi.State == MEM_COMMIT && exec_prot(mbi.Protect);
}

bool protect_remote(memory::ProcessReader& io, std::uintptr_t address, std::size_t size, DWORD protection, DWORD* old_protect) {
    if (!ok_addr(address) || !size || !io.handle()) return false;
    const std::uintptr_t mask = ~((std::uintptr_t)page_sz() - 1);
    const std::uintptr_t base = address & mask;
    const std::uintptr_t end = (address + size + page_sz() - 1) & mask;
    DWORD old = 0;
    if (!VirtualProtectEx(io.handle(), (void*)base, (SIZE_T)(end - base), protection, &old)) return false;
    if (old_protect) *old_protect = old;
    return true;
}

bool write_protected(memory::ProcessReader& io, std::uintptr_t address, const void* data, std::size_t size) {
    DWORD old = 0;
    const bool changed = protect_remote(io, address, size, PAGE_EXECUTE_READWRITE, &old);
    const bool wrote = io.write_bytes(address, data, size);
    if (changed) protect_remote(io, address, size, old, nullptr);
    return wrote;
}

bool mark_cfg(memory::ProcessReader& io, std::uintptr_t t) {
    static FARPROC proc = nullptr;
    if (!proc) {
        const char* mods[] = { "kernelbase.dll", "kernel32.dll", "api-ms-win-core-memory-l1-1-3.dll" };
        for (auto* m : mods) {
            HMODULE h = GetModuleHandleA(m);
            if (!h) h = LoadLibraryA(m);
            if (!h) continue;
            proc = GetProcAddress(h, "SetProcessValidCallTargets");
            if (proc) break;
        }
    }
    if (!proc || !io.handle()) return false;
    struct Info {
        ULONG_PTR Offset;
        ULONG Flags;
    } info{};
    info.Offset = t & (page_sz() - 1);
    info.Flags = 0x00000001;
    using Fn = BOOL(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, void*);
    return ((Fn)proc)(io.handle(), (void*)(t & ~((std::uintptr_t)page_sz() - 1)), page_sz(), 1, &info) != 0;
}

void patch_rel32(std::vector<std::uint8_t>& c, std::size_t o, std::size_t t) {
    const std::int32_t v = (std::int32_t)((std::ptrdiff_t)t - (std::ptrdiff_t)(o + 4));
    std::memcpy(c.data() + o, &v, 4);
}

bool hex_byte(const std::string& s, unsigned& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    unsigned long v = std::strtoul(s.c_str(), &end, 16);
    if (end == s.c_str() || *end || v > 0xFFul) return false;
    out = (unsigned)v;
    return true;
}

std::vector<std::uint8_t> make_thunk(std::uintptr_t state, std::uintptr_t orig) {
    static const char text[] =
        "db 48 83 EC 68\n"
        "db 49 BA\n"
        "imm64 state\n"
        "db 41 83 3A 00\n"
        "je tail\n"
        "db 4D 85 C0\n"
        "je tail\n"
        "db 4D 85 C9\n"
        "je tail\n"
        "db F3 41 0F 10 42 08\n"
        "db F3 41 0F 5C 00\n"
        "db F3 0F 11 44 24 40\n"
        "db F3 41 0F 10 4A 0C\n"
        "db F3 41 0F 5C 48 04\n"
        "db F3 0F 11 4C 24 44\n"
        "db F3 41 0F 10 52 10\n"
        "db F3 41 0F 5C 50 08\n"
        "db F3 0F 11 54 24 48\n"
        "db 0F 28 D8\n"
        "db F3 0F 59 DB\n"
        "db 0F 28 E1\n"
        "db F3 0F 59 E4\n"
        "db F3 0F 58 DC\n"
        "db 0F 28 E2\n"
        "db F3 0F 59 E4\n"
        "db F3 0F 58 DC\n"
        "db F3 0F 51 DB\n"
        "db 0F 57 ED\n"
        "db 0F 2E DD\n"
        "jbe tail\n"
        "db F3 41 0F 10 21\n"
        "db F3 0F 59 E4\n"
        "db F3 41 0F 10 69 04\n"
        "db F3 0F 59 ED\n"
        "db F3 0F 58 E5\n"
        "db F3 41 0F 10 69 08\n"
        "db F3 0F 59 ED\n"
        "db F3 0F 58 E5\n"
        "db F3 0F 51 E4\n"
        "db 0F 57 ED\n"
        "db 0F 2E E5\n"
        "jbe tail\n"
        "db 41 8B 42 04\n"
        "db A8 01\n"
        "jne wallbang\n"
        "dir_only:\n"
        "db 0F 28 EC\n"
        "db F3 0F 5E EB\n"
        "db F3 0F 59 C5\n"
        "db F3 0F 59 CD\n"
        "db F3 0F 59 D5\n"
        "db F3 41 0F 11 01\n"
        "db F3 41 0F 11 49 04\n"
        "db F3 41 0F 11 51 08\n"
        "db 49 FF 42 18\n"
        "jmp tail\n"
        "wallbang:\n"
        "db F3 41 0F 10 20\n"
        "db F3 41 0F 5C 62 20\n"
        "db F3 0F 59 E4\n"
        "db F3 41 0F 10 68 04\n"
        "db F3 41 0F 5C 6A 24\n"
        "db F3 0F 59 ED\n"
        "db F3 0F 58 E5\n"
        "db F3 41 0F 10 68 08\n"
        "db F3 41 0F 5C 6A 28\n"
        "db F3 0F 59 ED\n"
        "db F3 0F 58 E5\n"
        "db B8 00 00 10 41\n"
        "db 66 0F 6E E8\n"
        "db 0F 2F E5\n"
        "jb dir_only\n"
        "db F3 0F 5E C3\n"
        "db F3 0F 5E CB\n"
        "db F3 0F 5E D3\n"
        "db 0F 28 E0\n"
        "db F3 41 0F 59 62 14\n"
        "db F3 41 0F 10 6A 08\n"
        "db F3 0F 5C EC\n"
        "db F3 0F 11 6C 24 50\n"
        "db F3 0F 58 E4\n"
        "db F3 0F 11 64 24 40\n"
        "db 0F 28 E1\n"
        "db F3 41 0F 59 62 14\n"
        "db F3 41 0F 10 6A 0C\n"
        "db F3 0F 5C EC\n"
        "db F3 0F 11 6C 24 54\n"
        "db F3 0F 58 E4\n"
        "db F3 0F 11 64 24 44\n"
        "db 0F 28 E2\n"
        "db F3 41 0F 59 62 14\n"
        "db F3 41 0F 10 6A 10\n"
        "db F3 0F 5C EC\n"
        "db F3 0F 11 6C 24 58\n"
        "db F3 0F 58 E4\n"
        "db F3 0F 11 64 24 48\n"
        "db 4C 8D 44 24 50\n"
        "db 4C 8D 4C 24 40\n"
        "db 49 FF 42 18\n"
        "tail:\n"
        "db 48 8B 84 24 90 00 00 00\n"
        "db 48 89 44 24 20\n"
        "db 48 B8\n"
        "imm64 orig\n"
        "db FF D0\n"
        "db 48 83 C4 68\n"
        "db C3\n";
    std::istringstream in(text);

    std::vector<std::uint8_t> c;
    c.reserve(384);
    struct Hole { std::size_t at; std::string name; };
    struct Mark { std::size_t at; std::string name; };
    std::vector<Hole> holes;
    std::vector<Mark> jumps;
    std::vector<Mark> labels;

    auto rel = [&](const char* op, const std::string& name) {
        const unsigned char* b = nullptr;
        unsigned char je[] = { 0x0F, 0x84 };
        unsigned char jbe[] = { 0x0F, 0x86 };
        unsigned char jne[] = { 0x0F, 0x85 };
        unsigned char jb[] = { 0x0F, 0x82 };
        unsigned char jmp[] = { 0xE9 };
        std::size_t n = 0;
        if (!std::strcmp(op, "je")) { b = je; n = 2; }
        else if (!std::strcmp(op, "jbe")) { b = jbe; n = 2; }
        else if (!std::strcmp(op, "jne")) { b = jne; n = 2; }
        else if (!std::strcmp(op, "jb")) { b = jb; n = 2; }
        else if (!std::strcmp(op, "jmp")) { b = jmp; n = 1; }
        else return false;
        c.insert(c.end(), b, b + n);
        jumps.push_back({ c.size(), name });
        c.insert(c.end(), { 0, 0, 0, 0 });
        return true;
    };

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size() || line[i] == ';') continue;
        std::vector<std::string> tok;
        std::string cur;
        for (std::size_t k = i; k <= line.size(); ++k) {
            if (k == line.size() || line[k] == ' ' || line[k] == '\t') {
                if (!cur.empty()) { tok.push_back(cur); cur.clear(); }
            } else cur.push_back(line[k]);
        }
        if (tok.empty()) continue;
        if (tok[0].back() == ':') {
            tok[0].pop_back();
            labels.push_back({ c.size(), tok[0] });
            continue;
        }
        if (tok[0] == "db") {
            for (std::size_t t = 1; t < tok.size(); ++t) {
                unsigned b = 0;
                if (!hex_byte(tok[t], b)) return {};
                c.push_back((std::uint8_t)b);
            }
            continue;
        }
        if (tok[0] == "imm64" && tok.size() == 2) {
            holes.push_back({ c.size(), tok[1] });
            for (int n = 0; n < 8; ++n) c.push_back(0);
            continue;
        }
        if (tok.size() == 2 && rel(tok[0].c_str(), tok[1])) continue;
        return {};
    }

    auto find_label = [&](const std::string& name) -> std::size_t {
        for (const auto& m : labels)
            if (m.name == name) return m.at;
        return (std::size_t)-1;
    };
    for (const auto& j : jumps) {
        const std::size_t to = find_label(j.name);
        if (to == (std::size_t)-1) return {};
        patch_rel32(c, j.at, to);
    }
    bool wrote_state = false;
    bool wrote_orig = false;
    for (const auto& h : holes) {
        std::uint64_t v = 0;
        if (h.name == "state") { v = (std::uint64_t)state; wrote_state = true; }
        else if (h.name == "orig") { v = (std::uint64_t)orig; wrote_orig = true; }
        else return {};
        std::memcpy(c.data() + h.at, &v, 8);
    }
    if (!wrote_state || !wrote_orig) return {};
    return c;
}

bool looks_ours(memory::ProcessReader& io, std::uintptr_t a) {
    std::uint8_t b[6]{};
    if (!io.read_bytes(a, b, sizeof(b))) return false;
    return b[0] == 0x48 && b[1] == 0x83 && b[2] == 0xEC && b[3] == 0x68 && b[4] == 0x49 && b[5] == 0xBA;
}

std::uintptr_t extract_orig(memory::ProcessReader& io, std::uintptr_t stub) {
    std::uint8_t b[0x200]{};
    if (!io.read_bytes(stub, b, sizeof(b))) return 0;
    std::uintptr_t found = 0;
    for (std::size_t i = 0; i + 12 <= sizeof(b); ++i) {
        if (b[i] != 0x48 || b[i + 1] != 0xB8) continue;
        if (b[i + 10] != 0xFF || (b[i + 11] != 0xD0 && b[i + 11] != 0xE0)) continue;
        std::uintptr_t fn = 0;
        std::memcpy(&fn, b + i + 2, 8);
        if (ok_addr(fn) && region_exec(io, fn) && !looks_ours(io, fn)) found = fn;
    }
    return found;
}

std::uintptr_t slot_addr(memory::ProcessReader& io, std::uintptr_t base) {
    if (!base) return 0;
    const std::uintptr_t slot = base + Offsets::WorldRoot::RaycastBoundDesc + Offsets::WorldRoot::RaycastBoundFn;
    if (!ok_addr(slot)) return 0;
    std::uintptr_t fn = 0;
    if (!io.read(slot, fn) || !ok_addr(fn) || !region_exec(io, fn)) return 0;
    return slot;
}

std::uintptr_t find_cave(memory::ProcessReader& io, std::uintptr_t mod, std::size_t need, std::uintptr_t skip, bool cc_only) {
    IMAGE_DOS_HEADER dos{};
    if (!io.read(mod, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!io.read(mod + (std::uintptr_t)dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    const std::uintptr_t to = mod + nt.OptionalHeader.SizeOfImage;
    std::uintptr_t addr = mod + 0x1000;
    MEMORY_BASIC_INFORMATION mbi{};
    while (addr < to && VirtualQueryEx(io.handle(), (void*)addr, &mbi, sizeof(mbi))) {
        const std::uintptr_t rb = (std::uintptr_t)mbi.BaseAddress;
        const std::uintptr_t next = rb + mbi.RegionSize;
        if (next <= addr) break;
        if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && exec_prot(mbi.Protect)) {
            const std::uintptr_t s = rb > addr ? rb : addr;
            const std::uintptr_t e = next < to ? next : to;
            std::vector<std::uint8_t> buf(e > s ? (std::size_t)(e - s) : 0);
            if (buf.size() >= need && io.read_bytes(s, buf.data(), buf.size())) {
                std::size_t run = 0;
                for (std::size_t i = 0; i < buf.size(); ++i) {
                    const std::uint8_t b = buf[i];
                    if (b != 0xCC && (cc_only || (b != 0x00 && b != 0x90))) { run = 0; continue; }
                    if (++run < need + 4) continue;
                    const std::uintptr_t start = s + i + 1 - run;
                    const std::uintptr_t at = (start + 0x0F) & ~std::uintptr_t(0x0F);
                    if (at + need > start + run || at == skip) continue;
                    return at;
                }
            }
        }
        addr = next;
    }
    return 0;
}

std::uintptr_t find_dll_cave(memory::ProcessReader& io, std::size_t need, std::uintptr_t skip) {
    static const wchar_t* dlls[] = {
        L"uxtheme.dll", L"dwmapi.dll", L"msctf.dll", L"TextInputFramework.dll", L"CoreMessaging.dll",
        L"imm32.dll", L"gdi32.dll", L"ole32.dll", L"combase.dll", L"shcore.dll", L"sechost.dll",
        L"advapi32.dll", L"bcrypt.dll", L"gdi32full.dll", L"winsta.dll", L"win32u.dll", L"user32.dll",
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (const wchar_t* name : dlls) {
            const std::uintptr_t mod = io.module_base(name);
            if (!mod) continue;
            const std::uintptr_t cave = find_cave(io, mod, need, skip, pass == 0);
            if (cave) return cave;
        }
    }
    return 0;
}

std::uintptr_t place_stub(memory::ProcessReader& io, const std::vector<std::uint8_t>& thunk) {
    std::uintptr_t skip = 0;
    for (int i = 0; i < 8; ++i) {
        const std::uintptr_t cave = find_dll_cave(io, thunk.size(), skip);
        if (!cave) return 0;
        if (write_protected(io, cave, thunk.data(), thunk.size())) return cave;
        skip = cave;
    }
    return 0;
}

void drop(memory::ProcessReader& io) {
    if (g_hook.state) {
        std::uint32_t z = 0;
        io.write_bytes(g_hook.state, &z, sizeof(z));
    }
    if (g_hook.installed && g_hook.module && ok_addr(g_hook.original)) {
        const std::uintptr_t slot = slot_addr(io, g_hook.module);
        std::uintptr_t cur = 0;
        if (slot && io.read(slot, cur) && cur == g_hook.thunk)
            write_protected(io, slot, &g_hook.original, sizeof(g_hook.original));
    }
    if (g_hook.state && io.handle())
        VirtualFreeEx(io.handle(), (void*)g_hook.state, 0, MEM_RELEASE);
    g_hook = {};
}

}

bool ensure(memory::ProcessReader& io, std::uintptr_t module) {
    if (g_hook.installed) return true;
    if (!io.attached() || !module) { g_status = "no module"; return false; }
    const std::uintptr_t slot = slot_addr(io, module);
    if (!slot) { g_status = "no slot"; return false; }
    std::uintptr_t fn = 0;
    if (!io.read(slot, fn)) { g_status = "bad fn"; return false; }
    if (looks_ours(io, fn)) {
        const std::uintptr_t orig = extract_orig(io, fn);
        if (orig) fn = orig;
    }
    if (!ok_addr(fn) || !region_exec(io, fn) || looks_ours(io, fn)) { g_status = "bad fn"; return false; }
    g_hook.state = (std::uintptr_t)VirtualAllocEx(io.handle(), nullptr, page_sz(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_hook.state) { g_status = "alloc"; return false; }
    auto thunk = make_thunk(g_hook.state, fn);
    if (thunk.empty() || thunk.size() > k_cave) {
        VirtualFreeEx(io.handle(), (void*)g_hook.state, 0, MEM_RELEASE);
        g_hook.state = 0;
        g_status = "thunk";
        return false;
    }
    const std::uintptr_t stub = place_stub(io, thunk);
    if (!stub) {
        VirtualFreeEx(io.handle(), (void*)g_hook.state, 0, MEM_RELEASE);
        g_hook.state = 0;
        g_status = "cave";
        return false;
    }
    State empty{};
    empty.scale = 1.15f;
    if (!io.write_bytes(g_hook.state, &empty, sizeof(empty))) {
        drop(io);
        g_status = "state";
        return false;
    }
    FlushInstructionCache(io.handle(), (void*)stub, thunk.size());
    mark_cfg(io, stub);
    if (!write_protected(io, slot, &stub, sizeof(stub))) {
        drop(io);
        g_status = "slot write";
        return false;
    }
    std::uintptr_t check = 0;
    if (!io.read(slot, check) || check != stub) {
        drop(io);
        g_status = "slot write";
        return false;
    }
    g_hook.module = module;
    g_hook.original = fn;
    g_hook.thunk = stub;
    g_hook.installed = true;
    g_status = "hooked";
    return true;
}

void aim(memory::ProcessReader& io, float x, float y, float z, float cx, float cy, float cz, bool wallbang) {
    if (!g_hook.installed || !g_hook.state) return;
#pragma pack(push, 4)
    struct Payload {
        std::uint32_t reserved;
        float target_x;
        float target_y;
        float target_z;
        float scale;
        std::uint64_t calls;
        float cam_x;
        float cam_y;
        float cam_z;
    };
#pragma pack(pop)
    Payload p{};
    p.reserved = wallbang ? 1u : 0u;
    p.target_x = x;
    p.target_y = y;
    p.target_z = z;
    p.scale = 1.15f;
    p.cam_x = cx;
    p.cam_y = cy;
    p.cam_z = cz;
    // the call counter sits between the target and the camera: the hook counts it, it is not written here
    io.write_bytes(g_hook.state + offsetof(State, reserved), &p, offsetof(Payload, calls));
    io.write_bytes(g_hook.state + offsetof(State, cam_x), &p.cam_x, sizeof(float) * 3);
    std::uint32_t one = 1;
    io.write_bytes(g_hook.state + offsetof(State, active), &one, sizeof(one));
    g_status = "hooked, aim";
}

void clear(memory::ProcessReader& io) {
    if (!g_hook.state) return;
    std::uint32_t z = 0;
    io.write_bytes(g_hook.state, &z, sizeof(z));
    if (g_hook.installed) g_status = "hooked";
}

void remove(memory::ProcessReader& io) {
    drop(io);
    g_status = "off";
}

std::uint64_t hits(memory::ProcessReader& io) {
    std::uint64_t n = 0;
    if (!g_hook.installed || !g_hook.state || !io.read(g_hook.state + offsetof(State, calls), n)) return 0;
    return n;
}

const char* status() {
    return g_status;
}

}
