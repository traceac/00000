#pragma once

#include "../cache/snapshot.h"
#include "../memory/process_reader.h"
#include <string>
#include <vector>

namespace cheat::process {
class GameDataProvider final {
public:
    GameDataProvider();
    ~GameDataProvider();
    [[nodiscard]] cache::Snapshot collect();
    [[nodiscard]] const std::string& status() const { return status_; }

private:
    bool read_roblox_string(std::uintptr_t string_object, std::string& output);
    bool read_name(std::uintptr_t instance, std::string& output);
    bool read_class_name(std::uintptr_t instance, std::string& output);
    bool collect_children(std::uintptr_t parent, std::vector<std::uintptr_t>& out);
    bool find_child_class(std::uintptr_t parent, const char* class_name, std::uintptr_t& child);
    bool find_child_name(std::uintptr_t parent, const char* name, std::uintptr_t& child);
    bool is_datamodel(std::uintptr_t address);
    std::uintptr_t resolve_datamodel();
    cache::Player read_player(std::uintptr_t instance, std::uintptr_t local_player);
    void collect_parts(std::uintptr_t model, cache::Player& player);
    bool valid(std::uintptr_t address) const;
    memory::ProcessReader reader_;
    std::uintptr_t module_base_ = 0;
    std::uintptr_t data_model_ = 0;
    std::string status_ = "not initialized";
};
} // namespace cheat::process
