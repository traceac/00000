#include "find_dll_cave.h"
#include "../write-protected/write_protected.h"
#include "../../core/link.h"

#include <windows.h>

#include <vector>

namespace cheat::luavm::gate {
namespace {
std::uintptr_t find_cave(std::uintptr_t mod, std::size_t need, bool cc_only) {
    IMAGE_DOS_HEADER dos{};
    if (!io().read(mod, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!io().read(mod + (std::uintptr_t)dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    const std::uintptr_t to = mod + nt.OptionalHeader.SizeOfImage;
    std::uintptr_t addr = mod + 0x1000;
    MEMORY_BASIC_INFORMATION mbi{};
    while (addr < to && VirtualQueryEx(io().handle(), (void*)addr, &mbi, sizeof(mbi))) {
        const std::uintptr_t rb = (std::uintptr_t)mbi.BaseAddress;
        const std::uintptr_t next = rb + mbi.RegionSize;
        if (next <= addr) break;
        if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && executable_page(mbi.Protect)) {
            const std::uintptr_t s = rb > addr ? rb : addr;
            const std::uintptr_t e = next < to ? next : to;
            std::vector<std::uint8_t> buf(e > s ? (std::size_t)(e - s) : 0);
            if (buf.size() >= need && io().read_bytes(s, buf.data(), buf.size())) {
                std::size_t run = 0;
                for (std::size_t i = 0; i < buf.size(); ++i) {
                    const std::uint8_t b = buf[i];
                    if (b != 0xCC && (cc_only || (b != 0x00 && b != 0x90))) { run = 0; continue; }
                    if (++run < need + 4) continue;
                    const std::uintptr_t start = s + i + 1 - run;
                    const std::uintptr_t cave = (start + 0x0F) & ~std::uintptr_t(0x0F);
                    if (cave + need > start + run) continue;
                    return cave;
                }
            }
        }
        addr = next;
    }
    return 0;
}
} // namespace

std::uintptr_t find_dll_cave(std::size_t need) {
    static const wchar_t* dlls[] = {
        L"winsta.dll", L"win32u.dll", L"uxtheme.dll", L"dwmapi.dll", L"msctf.dll", L"TextInputFramework.dll",
        L"CoreMessaging.dll", L"imm32.dll", L"gdi32.dll", L"ole32.dll", L"combase.dll", L"shcore.dll",
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (const wchar_t* name : dlls) {
            const std::uintptr_t mod = io().module_base(name);
            if (!mod) continue;
            const std::uintptr_t cave = find_cave(mod, need, pass == 0);
            if (cave) return cave;
        }
    }
    return 0;
}
} // namespace cheat::luavm::gate
