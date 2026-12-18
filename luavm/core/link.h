#pragma once

#include "../../memory/process_reader.h"
#include <cstddef>
#include <cstdint>
#include <string>

namespace cheat::luavm {
memory::ProcessReader& io();
bool open();
std::uintptr_t module();
std::size_t module_size();
std::uintptr_t datamodel();
bool plausible(std::uintptr_t address);
bool read_string(std::uintptr_t object, std::string& out);
bool section(const char* name, std::uintptr_t& va, std::size_t& size);
} // namespace cheat::luavm
