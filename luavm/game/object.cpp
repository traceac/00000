#include "object.h"
#include "../core/link.h"
#include "../../offsets/offsets.h"

namespace cheat::luavm::game {
bool read_class(std::uint64_t inst, std::string& out) {
    std::uintptr_t descriptor = 0;
    std::uintptr_t name = 0;
    if (!io().read(inst + Offsets::Instance::ClassDescriptor, descriptor) || !plausible(descriptor)) return false;
    if (!io().read(descriptor + Offsets::Instance::ClassName, name) || !plausible(name)) return false;
    return read_string(name, out);
}

bool read_name(std::uint64_t inst, std::string& out) {
    std::uintptr_t container = 0;
    if (!io().read(inst + Offsets::Instance::NameContainer, container) || !plausible(container)) return false;
    return read_string(container + Offsets::Instance::Name, out);
}

std::uint64_t parent_of(std::uint64_t inst) {
    std::uintptr_t parent = 0;
    io().read(inst + Offsets::Instance::Parent, parent);
    return plausible(parent) ? parent : 0;
}

bool children(std::uint64_t inst, std::vector<std::uint64_t>& out) {
    out.clear();
    std::uintptr_t kids = 0;
    std::uintptr_t first = 0;
    std::uintptr_t last = 0;
    if (!io().read(inst + Offsets::Instance::ChildrenStart, kids) || !plausible(kids)) return false;
    if (!io().read(kids, first) || !io().read(kids + Offsets::Instance::ChildrenEnd, last)) return false;
    if (!plausible(first) || last <= first || last - first > 0x100000) return false;
    for (std::uintptr_t p = first; p < last; p += Offsets::Instance::ChildrenStride) {
        std::uintptr_t child = 0;
        if (io().read(p, child) && plausible(child)) out.push_back(child);
    }
    return true;
}
} // namespace cheat::luavm::game
