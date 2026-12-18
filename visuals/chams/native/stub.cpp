#include "stub.h"
#include "../../../memory/asm_loader.h"
#include "../../../offsets/offsets.h"

#include <cstdint>
#include <vector>

namespace cheat::chams::native {
namespace {
const char k_present[] =
#include "present_thunk.asm"
;
const char k_create[] =
#include "create_stub.asm"
;
const char k_interp[] =
#include "interp.asm"
;
const char k_draw[] =
#include "draw_thunk.asm"
;
} // namespace

std::vector<std::uint8_t> present_thunk(std::uintptr_t state, std::uintptr_t create, std::uintptr_t interp) {
    return memory::load_asm(k_present, { { "state", state }, { "create", create }, { "interp", interp } });
}

std::vector<std::uint8_t> create_stub(std::uintptr_t state) {
    return memory::load_asm(k_create, { { "state", state } });
}

std::vector<std::uint8_t> interp_stub(std::uintptr_t state) {
    return memory::load_asm(k_interp, { { "state", state } });
}

std::vector<std::uint8_t> draw_thunk(std::uintptr_t state) {
    namespace nc = Offsets::NativeChams;
    return memory::load_asm(k_draw, { { "state", state }, { "wrapper_step", nc::WrapperRetStep }, { "item_slot", nc::ItemSlot },
        { "item_desc", nc::ItemDesc }, { "desc_geom", nc::DescGeometry }, { "item_entity", nc::ItemEntity } });
}
} // namespace cheat::chams::native
