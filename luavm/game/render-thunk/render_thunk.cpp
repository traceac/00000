#include "render_thunk.h"
#include "../../../memory/asm_loader.h"

namespace cheat::luavm::render_step {
namespace {
const char k_thunk[] =
#include "render_thunk.asm"
;
constexpr std::uint64_t k_budget = 0xC00000ull;
} // namespace

std::vector<std::uint8_t> render_thunk(std::uintptr_t step, std::uintptr_t page) {
    return memory::load_asm(k_thunk, { { "step", step }, { "page", page }, { "budget", k_budget } });
}
} // namespace cheat::luavm::render_step
