#pragma once

#include <windows.h>
#include "d3d11_renderer.h"
#include "../cache/snapshot_store.h"
#include "../memory/process_reader.h"
#include <atomic>
#include <thread>

namespace cheat::render {
class Overlay final {
public:
    explicit Overlay(cache::SnapshotStore& store);
    ~Overlay();
    bool start();
    void stop();

private:
    static long __stdcall window_proc(HWND__*, unsigned int, unsigned long long, long long);
    bool create_window();
    bool sync_to_roblox();
    void run();
    void render_gui();
    void draw_boxes();

    cache::SnapshotStore& store_;
    memory::ProcessReader view_reader_;
    std::uintptr_t module_base_ = 0;
    HWND__* hwnd_ = nullptr;
    int client_w_ = 0;
    int client_h_ = 0;
    D3D11Renderer renderer_;
    std::atomic_bool running_{false};
    std::thread thread_;
};
} // namespace cheat::render
