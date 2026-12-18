#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cheat::luavm::reflect {
struct Member {
    std::uintptr_t desc = 0;
    std::string type;
};

std::uintptr_t creator(const std::string& class_name);
std::uintptr_t bound_slot(const char* name);
void bound_slots(const char* const* names, int count, std::uintptr_t* slots);
void bound_slots_all(const char* name, std::vector<std::uintptr_t>& out);
bool member(std::uint64_t inst, const std::string& name, Member& out);
std::uintptr_t accessor(const Member& m);
bool writable(std::uintptr_t acc);
bool method(std::uint64_t inst, const std::string& name, std::uintptr_t& fn, std::uintptr_t& self, std::string& type);
} // namespace cheat::luavm::reflect
