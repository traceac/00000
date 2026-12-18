#pragma once

#include <string>

namespace cheat::luavm::panel {
void draw();
void output_window(float x, float y);
void set_source(const std::string& text);
std::string source();
void reveal();
bool take_focus();
} // namespace cheat::luavm::panel
