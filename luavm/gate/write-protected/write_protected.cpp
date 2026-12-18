#include "write_protected.h"
#include "../../core/link.h"

#include <windows.h>

namespace cheat::luavm::gate {
namespace {
bool protect_remote(std::uintptr_t address, std::size_t size, DWORD protection, DWORD* old_protect) {
    const std::uintptr_t mask = ~((std::uintptr_t)page_size() - 1);
    const std::uintptr_t base = address & mask;
    const std::uintptr_t end = (address + size + page_size() - 1) & mask;
    DWORD old = 0;
    if (!VirtualProtectEx(io().handle(), (void*)base, (SIZE_T)(end - base), protection, &old)) return false;
    if (old_protect) *old_protect = old;
    return true;
}
} // namespace

std::size_t page_size() {
    static std::size_t p = 0;
    if (!p) {
        SYSTEM_INFO i{};
        GetSystemInfo(&i);
        p = i.dwPageSize ? (std::size_t)i.dwPageSize : 0x1000u;
    }
    return p;
}

bool executable_page(unsigned long protect) {
    const DWORD x = protect & 0xFF;
    return x == PAGE_EXECUTE || x == PAGE_EXECUTE_READ || x == PAGE_EXECUTE_READWRITE || x == PAGE_EXECUTE_WRITECOPY;
}

bool write_protected(std::uintptr_t address, const void* data, std::size_t size) {
    DWORD old = 0;
    const bool changed = protect_remote(address, size, PAGE_EXECUTE_READWRITE, &old);
    const bool wrote = io().write_bytes(address, data, size);
    if (changed) protect_remote(address, size, old, nullptr);
    return wrote;
}
} // namespace cheat::luavm::gate
