#include "mark_cfg.h"
#include "../write-protected/write_protected.h"
#include "../../core/link.h"

#include <windows.h>

namespace cheat::luavm::gate {
bool mark_cfg(std::uintptr_t target) {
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
    if (!proc) return false;
    struct Info {
        ULONG_PTR Offset;
        ULONG Flags;
    } info{};
    info.Offset = target & (page_size() - 1);
    info.Flags = 0x00000001;
    using Fn = BOOL(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, void*);
    return ((Fn)proc)(io().handle(), (void*)(target & ~((std::uintptr_t)page_size() - 1)), page_size(), 1, &info) != 0;
}
} // namespace cheat::luavm::gate
