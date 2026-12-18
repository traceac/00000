#pragma once

#include <cstdint>
#include <string>

namespace cheat::explorer {
bool is_script_class(const std::string& cls);
std::string decompile_text(std::uintptr_t addr, const std::string& name, const std::string& cls);
void decompile_script(std::uintptr_t addr, const std::string& name, const std::string& cls);
void draw_decomp_windows();
}
