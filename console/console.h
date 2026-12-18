#pragma once

#include "../cache/snapshot.h"
#include <string>

namespace cheat::console {
void initialize();
void shutdown();
void print_snapshot(const cache::Snapshot& snapshot);
void print_offsets_diagnostics();
void print_runtime_status(const std::string& provider_status);
} // namespace cheat::console