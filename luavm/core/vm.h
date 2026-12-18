#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cheat::luavm {
enum class Level { out, warn, err };

struct Line {
    Level level;
    std::string text;
};

struct ScriptInfo {
    int id;
    std::string name;
    unsigned seconds;
    bool stopping;
};

struct LogView {
    std::size_t epoch;
    std::size_t size;
};

int run(const std::string& source);
int current();
std::vector<ScriptInfo> scripts();
void kill(int id);
void kill_all();
bool stopping();
void stop();
void log(Level level, const std::string& text);
void clear_log();
std::vector<Line> lines();
LogView log_view();
std::vector<Line> lines_from(std::size_t first);
} // namespace cheat::luavm
