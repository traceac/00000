#pragma once

#include "code.h"
#include <string>

namespace cheat::luavm::panel {
class Editor {
public:
    Editor();
    void draw(const char* id, float width, float height);
    const std::string& text() const { return code_.text(); }
    void set(const std::string& s);
    void clear();
    bool active() const { return active_; }

private:
    void keys(double now);

    Code code_;
    bool active_ = false;
    bool follow_ = false;
    double blink_ = 0;
    int frame_ = -10;
    int page_ = 10;
};
} // namespace cheat::luavm::panel
