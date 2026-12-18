#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cheat::explorer {
struct Inst {
    std::uintptr_t address = 0;
    std::string name;
    std::string cls;
    std::string path;
};

void draw();
bool resolve_path(const std::string& path, Inst& out, std::string& err);
bool list_children(const std::string& path, std::vector<Inst>& out, std::string& err);
bool find_inst(const std::string& name, const std::string& cls, int limit, std::vector<Inst>& out, std::string& err);
}
