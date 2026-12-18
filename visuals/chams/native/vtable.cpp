#include "vtable.h"
#include "state.h"
#include "../../../memory/process_reader.h"

#include <windows.h>

#include <cstdint>
#include <vector>

namespace cheat::chams::native {
namespace {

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

bool protect(memory::ProcessReader& io, std::uintptr_t address, std::size_t size, DWORD protection, DWORD* old_protect) {
    if (!ok_addr(address) || !size || !io.handle()) return false;
    const std::uintptr_t mask = ~((std::uintptr_t)page_sz() - 1);
    const std::uintptr_t base = address & mask;
    const std::uintptr_t end = (address + size + page_sz() - 1) & mask;
    DWORD old = 0;
    if (!VirtualProtectEx(io.handle(), (void*)base, (SIZE_T)(end - base), protection, &old)) return false;
    if (old_protect) *old_protect = old;
    return true;
}

int vt_len(memory::ProcessReader& io, std::uintptr_t vt) {
    std::uint64_t v[k_vt_cap]{};
    if (!io.read_bytes(vt, v, sizeof(v))) return 0;
    int n = 0;
    for (; n < k_vt_cap; ++n) {
        const auto fn = (std::uintptr_t)v[n];
        if (!ok_addr(fn)) break;
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQueryEx(io.handle(), (void*)fn, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || !exec_prot(mbi.Protect))
            break;
    }
    return n;
}

int clone_vt(memory::ProcessReader& io, std::uintptr_t src, std::uintptr_t dst, int slot, std::uintptr_t thunk, std::uintptr_t* orig) {
    const int n = vt_len(io, src);
    if (n <= slot) return 0;
    const std::size_t bytes = (std::size_t)(n + 1) * 8;
    std::vector<std::uint64_t> v((std::size_t)n + 1);
    if (!io.read_bytes(src - 8, v.data(), bytes)) return 0;
    *orig = (std::uintptr_t)v[(std::size_t)slot + 1];
    if (!ok_addr(*orig)) return 0;
    v[(std::size_t)slot + 1] = thunk;
    if (!io.write_bytes(dst - 8, v.data(), bytes)) return 0;
    return n;
}

bool add_patch(memory::ProcessReader& io, VtMap& m, std::uintptr_t at, std::uintptr_t thunk) {
    if (!ok_addr(at) || !ok_addr(thunk) || m.npatch >= 16) return false;
    std::uint64_t old = 0;
    if (!io.read(at, old) || !old) return false;
    if (old == thunk) return true;
    for (int i = 0; i < m.npatch; ++i)
        if (m.patches[i].at == at) return true;
    DWORD prot = 0;
    if (!protect(io, at, 8, PAGE_READWRITE, &prot)) return false;
    const bool ok = io.write_bytes(at, &thunk, sizeof(thunk));
    protect(io, at, 8, prot, nullptr);
    if (!ok) return false;
    m.patches[m.npatch].at = at;
    m.patches[m.npatch].old = old;
    ++m.npatch;
    return true;
}

std::uintptr_t find_in(memory::ProcessReader& io, std::uintptr_t mod, std::size_t need) {
    IMAGE_DOS_HEADER dos{};
    if (!io.read(mod, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!io.read(mod + (std::uintptr_t)dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    if (nt.OptionalHeader.SizeOfImage < 0x2000) return 0;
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
                    if (b != 0x00 && b != 0xCC) { run = 0; continue; }
                    if (++run < need) continue;
                    const std::uintptr_t start = s + i + 1 - run;
                    const std::uintptr_t at = (start + 0x0F) & ~std::uintptr_t(0x0F);
                    if (at < start || at + need > start + run) continue;
                    return at;
                }
            }
        }
        addr = next;
    }
    return 0;
}

} // namespace

bool mark_cfg(memory::ProcessReader& io, std::uintptr_t t) {
    static FARPROC proc = nullptr;
    if (!proc) {
        const char* mods[] = { "kernelbase.dll", "kernel32.dll", "api-ms-win-core-memory-l1-1-3.dll" };
        for (auto* name : mods) {
            HMODULE h = GetModuleHandleA(name);
            if (!h) h = LoadLibraryA(name);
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

bool write_exec(memory::ProcessReader& io, std::uintptr_t at, const void* data, std::size_t n) {
    if (!ok_addr(at) || !data || !n) return false;
    DWORD old = 0;
    const bool changed = protect(io, at, n, PAGE_EXECUTE_READWRITE, &old);
    const bool ok = io.write_bytes(at, data, n);
    if (changed) protect(io, at, n, old, nullptr);
    return ok;
}

std::uintptr_t find_cave(memory::ProcessReader& io, std::size_t need) {
    static const wchar_t* dlls[] = {
        L"winsta.dll", L"win32u.dll", L"uxtheme.dll", L"dwmapi.dll", L"msctf.dll",
        L"TextInputFramework.dll", L"CoreMessaging.dll", L"user32.dll", L"imm32.dll",
        L"gdi32.dll", L"ole32.dll", L"combase.dll",
    };
    for (const wchar_t* name : dlls) {
        const std::uintptr_t mod = io.module_base(name);
        if (!mod) continue;
        const std::uintptr_t cave = find_in(io, mod, need);
        if (cave) return cave;
    }
    return 0;
}

bool hook_vt(memory::ProcessReader& io, VtMap& m) {
    if (!m.present_thunk || !m.draw_thunk || !m.dc || !m.swap || !m.vt_mem || !m.state) return false;
    std::uint64_t dc_vt = 0;
    std::uint64_t swap_vt = 0;
    if (!io.read(m.dc, dc_vt) || !io.read(m.swap, swap_vt)) return false;
    if (!ok_addr((std::uintptr_t)dc_vt) || !ok_addr((std::uintptr_t)swap_vt)) return false;
    if ((std::uintptr_t)dc_vt == m.dc_vt || (std::uintptr_t)swap_vt == m.swap_vt) return false;
    m.swap_vt = m.vt_mem + 8;
    m.dc_vt = m.vt_mem + 0x1000 + 8;
    m.orig_present = 0;
    m.orig_draw = 0;
    m.nswvt = clone_vt(io, (std::uintptr_t)swap_vt, m.swap_vt, k_slot_present, m.present_thunk, &m.orig_present);
    m.ndcvt = clone_vt(io, (std::uintptr_t)dc_vt, m.dc_vt, k_slot_dc_draw, m.draw_thunk, &m.orig_draw);
    if (!m.nswvt || !m.ndcvt) return false;
    if (!io.write_bytes(m.state + offsetof(RemoteState, orig_present), &m.orig_present, sizeof(m.orig_present))) return false;
    if (!io.write_bytes(m.state + offsetof(RemoteState, orig_draw), &m.orig_draw, sizeof(m.orig_draw))) return false;
    if (!add_patch(io, m, m.swap, m.swap_vt)) return false;
    return add_patch(io, m, m.dc, m.dc_vt);
}

void unhook_vt(memory::ProcessReader& io, VtMap& m) {
    for (int i = 0; i < m.npatch; ++i) {
        if (!m.patches[i].at) continue;
        DWORD prot = 0;
        if (protect(io, m.patches[i].at, 8, PAGE_READWRITE, &prot)) {
            io.write_bytes(m.patches[i].at, &m.patches[i].old, sizeof(m.patches[i].old));
            protect(io, m.patches[i].at, 8, prot, nullptr);
        }
        m.patches[i] = {};
    }
    m.npatch = 0;
    m.dc_vt = 0;
    m.swap_vt = 0;
}

bool hook_slot(memory::ProcessReader& io, SlotHook& h, int slot, std::uintptr_t thunk) {
    if (!h.obj || !h.vt_mem || !ok_addr(thunk)) return false;
    std::uint64_t vt = 0;
    if (!io.read(h.obj, vt) || !ok_addr((std::uintptr_t)vt)) return false;
    if ((std::uintptr_t)vt == h.vt_mem + 8) return false;
    if (!clone_vt(io, (std::uintptr_t)vt, h.vt_mem + 8, slot, thunk, &h.orig_fn)) return false;
    const std::uint64_t nv = h.vt_mem + 8;
    DWORD prot = 0;
    if (!protect(io, h.obj, 8, PAGE_READWRITE, &prot)) return false;
    const bool ok = io.write_bytes(h.obj, &nv, sizeof(nv));
    protect(io, h.obj, 8, prot, nullptr);
    if (!ok) return false;
    h.orig_vptr = (std::uintptr_t)vt;
    h.on = true;
    return true;
}

void unhook_slot(memory::ProcessReader& io, SlotHook& h) {
    if (!h.on) return;
    DWORD prot = 0;
    if (protect(io, h.obj, 8, PAGE_READWRITE, &prot)) {
        const std::uint64_t ov = h.orig_vptr;
        io.write_bytes(h.obj, &ov, sizeof(ov));
        protect(io, h.obj, 8, prot, nullptr);
    }
    h.on = false;
}

} // namespace cheat::chams::native
