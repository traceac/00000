#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace LuauLift
{
	std::string Decompile(const std::vector<std::uint8_t>& bc, const char* name);
	std::string Disassemble(const std::vector<std::uint8_t>& bc, const char* name);
}
