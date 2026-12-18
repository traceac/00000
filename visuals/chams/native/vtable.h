#pragma once

#include <cstddef>
#include <cstdint>

namespace cheat::memory { class ProcessReader; }

namespace cheat::chams::native {

struct Patch {
    std::uintptr_t at = 0;
    std::uint64_t old = 0;
};

struct VtMap {
    std::uintptr_t state = 0;
    std::uintptr_t present_thunk = 0;
    std::uintptr_t draw_thunk = 0;
    std::uintptr_t dc = 0;
    std::uintptr_t swap = 0;
    std::uintptr_t vt_mem = 0;
    std::uintptr_t dc_vt = 0;
    std::uintptr_t swap_vt = 0;
    std::uintptr_t orig_present = 0;
    std::uintptr_t orig_draw = 0;
    Patch patches[16]{};
    int npatch = 0;
    int nswvt = 0;
    int ndcvt = 0;
};

struct SlotHook {
    std::uintptr_t obj = 0;
    std::uintptr_t vt_mem = 0;
    std::uintptr_t orig_vptr = 0;
    std::uintptr_t orig_fn = 0;
    bool on = false;
};

bool mark_cfg(memory::ProcessReader& io, std::uintptr_t t);
bool write_exec(memory::ProcessReader& io, std::uintptr_t at, const void* data, std::size_t n);
std::uintptr_t find_cave(memory::ProcessReader& io, std::size_t need);
bool hook_vt(memory::ProcessReader& io, VtMap& m);
void unhook_vt(memory::ProcessReader& io, VtMap& m);
bool hook_slot(memory::ProcessReader& io, SlotHook& h, int slot, std::uintptr_t thunk);
void unhook_slot(memory::ProcessReader& io, SlotHook& h);

} // namespace cheat::chams::native
