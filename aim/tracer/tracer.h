#pragma once

#include <cstdint>

namespace cheat::cache { struct Snapshot; }
namespace cheat::memory { class ProcessReader; }

namespace cheat::tracer {

constexpr int k_max_shots = 8;

// what the shader of the fx pass reads: five settings rows and three rows per shot (muzzle and age, hit and life, seed)
struct Frame {
    float head[5][4];
    float shots[k_max_shots * 3][4];
    int count;
};

// the option is on, the fx pass has to be ready for the first shot
bool enabled();
// a shot is alive, the pass has to run
bool alive();
// a ray the silent hook turned toward target landed: the shot goes from the gun to the hit
void fire(memory::ProcessReader& io, const cache::Snapshot* snap, const float (&target)[3], const float (&cam)[3]);
// a shot along the view of the camera, to see the tracers without a hit
void test(memory::ProcessReader& io, std::uintptr_t module, const cache::Snapshot* snap);
// the shots alive now in the layout of the shader, false when there is none
bool collect(Frame& out);
// where the last shot started from
const char* origin();

} // namespace cheat::tracer
