#include "runtime.h"
#include "../luavm/core/vm.h"
#include "../ui/imgui_ui.h"
#include <chrono>
#include <thread>
#include <windows.h>
#include <timeapi.h>

namespace cheat::app {
bool Runtime::start() {
    if (started_) return true;
    // Sleep(1) takes 15 ms in this process without it, frame waits and gate polls snap to that
    timeBeginPeriod(1);
    console::initialize();
    console::print_offsets_diagnostics();
    console::print_runtime_status(cache_.status());
    cache_.start();
    overlay_.start();
    started_ = true;
    while (started_) {
        if (const auto snapshot = store_.read()) console::print_snapshot(*snapshot);
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if ((GetAsyncKeyState(VK_END) & 1) && !ui::typing) stop();
    }
    return true;
}
void Runtime::stop() {
    if (!started_) return;
    started_ = false;
    luavm::stop();
    overlay_.stop();
    cache_.stop();
    console::shutdown();
    timeEndPeriod(1);
}
} // namespace cheat::app
