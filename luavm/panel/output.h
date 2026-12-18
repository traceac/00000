#pragma once

#include "../core/vm.h"

#include <cstddef>
#include <string>
#include <vector>

namespace cheat::luavm::panel {
class Output {
public:
    void draw(const char* id, float width, float height);
    void copy_all() const;
    void copy() const;
    void clear();

private:
    struct Pos {
        std::size_t line = 0;
        std::size_t off = 0;
    };

    struct Row {
        std::size_t line;
        std::size_t b;
        std::size_t e;
    };

    void sync();
    void wrap(std::size_t line);
    void rewrap();
    bool has_selection() const { return anchor_.line != cursor_.line || anchor_.off != cursor_.off; }
    std::string selected() const;
    void select_all();
    void select_word(Pos p);

    std::vector<Line> lines_;
    std::vector<Row> rows_;
    std::size_t cols_ = 0;
    std::size_t epoch_ = 0;
    std::size_t seen_ = 0;
    Pos anchor_;
    Pos cursor_;
    bool active_ = false;
    int frame_ = -10;
};
} // namespace cheat::luavm::panel
