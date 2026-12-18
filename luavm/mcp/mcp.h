#pragma once

#include <string>

namespace cheat::luavm::mcp {
void set_enabled(bool on);
bool enabled();
std::string status();
}
