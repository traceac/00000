#include "silent.h"
#include "../raycast/raycast_hook.h"
#include "../tracer/tracer.h"
#include "../../cache/snapshot.h"
#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../ui/imgui_ui.h"
#include "../../../gui/imgui/imgui.h"

#include <windows.h>
#include <cstdint>
#include <cmath>

namespace cheat::silent {
namespace {

bool w2s(const float v[4][4], float sw, float sh, float x, float y, float z, float& sx, float& sy) {
    float cx = v[0][0] * x + v[0][1] * y + v[0][2] * z + v[0][3];
    float cy = v[1][0] * x + v[1][1] * y + v[1][2] * z + v[1][3];
    float cw = v[3][0] * x + v[3][1] * y + v[3][2] * z + v[3][3];
    if (cw < 0.1f) return false;
    cx /= cw;
    cy /= cw;
    sx = sw * 0.5f * cx + sw * 0.5f;
    sy = -sh * 0.5f * cy + sh * 0.5f;
    return true;
}

std::uint64_t part_prim(const cache::Player& player, int kind) {
    if (kind == 3) return player.root;
    const char* a = "Head";
    const char* b = nullptr;
    if (kind == 1) { a = "UpperTorso"; b = "Torso"; }
    else if (kind == 2) { a = "LowerTorso"; b = "Torso"; }
    else if (kind == 4) { a = "LeftHand"; b = "Left Arm"; }
    else if (kind == 5) { a = "RightHand"; b = "Right Arm"; }
    else if (kind == 6) { a = "LeftFoot"; b = "Left Leg"; }
    else if (kind == 7) { a = "RightFoot"; b = "Right Leg"; }
    for (const auto& part : player.parts)
        if (part.name == a || (b && part.name == b)) return part.primitive;
    return 0;
}

bool read_cam(memory::ProcessReader& io, std::uintptr_t module, float& x, float& y, float& z) {
    std::uintptr_t fake = 0;
    if (!io.read(module + Offsets::FakeDataModel::Pointer, fake) || fake < 0x10000) return false;
    std::uintptr_t dm = 0;
    if (!io.read(fake + Offsets::FakeDataModel::RealDataModel, dm) || dm < 0x10000) return false;
    std::uintptr_t ws = 0;
    if (!io.read(dm + Offsets::DataModel::Workspace, ws) || ws < 0x10000) return false;
    std::uintptr_t cam = 0;
    if (!io.read(ws + Offsets::Workspace::CurrentCamera, cam) || cam < 0x10000) return false;
    float p[3]{};
    if (!io.read_bytes(cam + Offsets::Camera::Position, p, sizeof(p))) return false;
    x = p[0];
    y = p[1];
    z = p[2];
    return true;
}

void team_of(memory::ProcessReader& io, std::uint64_t inst, std::uint64_t& team, int& color) {
    team = 0;
    color = 0;
    if (!inst || !io.read(inst + Offsets::Player::Team, team) || team < 0x10000) {
        team = 0;
        return;
    }
    io.read(team + Offsets::Team::TeamColor, color);
}

ImU32 pack(const float* c) {
    return IM_COL32((int)(c[0] * 255.f), (int)(c[1] * 255.f), (int)(c[2] * 255.f), (int)(c[3] * 255.f));
}

std::uint64_t stuck = 0;
std::uint64_t roll_id = 0;
bool roll_ok = true;

std::uint64_t seen_hits = 0;
bool lmb_prev = false;
bool owed = false;
bool turned_since = false;
DWORD press_at = 0;
DWORD shot_at = 0;
DWORD last_t_at = 0;
float last_t[3]{};
float last_cam[3]{};

// One tracer per click and one per rate while the mouse is held. The bullet of the game rays again on every frame of
// its flight, so a turned ray is not a shot by itself: the mouse going down owes a tracer and the first ray turned
// after it pays.
void watch_shots(memory::ProcessReader& io, const cache::Snapshot* snap) {
    const DWORD now = GetTickCount();
    const bool lmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (lmb && !lmb_prev) {
        press_at = now;
        owed = true;
        turned_since = false;
    }
    lmb_prev = lmb;
    const std::uint64_t hits = raycast::hits(io);
    if (hits < seen_hits) seen_hits = hits;
    if (hits > seen_hits) turned_since = true;
    seen_hits = hits;
    if (owed && now - press_at > 300) owed = false;
    if (!ui::tracers || !turned_since || now - last_t_at > 400) return;
    if (!owed && !(lmb && now - shot_at >= (DWORD)ui::tracer_rate)) return;
    owed = false;
    turned_since = false;
    shot_at = now;
    tracer::fire(io, snap, last_t, last_cam);
}

}

void tick(memory::ProcessReader& io, std::uintptr_t module, int width, int height, const cache::Snapshot* snap) {
    if (ui::tracer_test) {
        ui::tracer_test = false;
        if (io.attached() && module) tracer::test(io, module, snap);
    }
    if (!ui::silent || !io.attached() || !module) {
        stuck = 0;
        roll_id = 0;
        raycast::remove(io);
        return;
    }
    if (!raycast::ensure(io, module)) return;
    watch_shots(io, snap);
    const float sw = (float)width;
    const float sh = (float)height;
    const float mx = sw * 0.5f;
    const float my = sh * 0.5f;
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    if (width >= 2 && height >= 2) {
        const ImU32 fov_col = pack(ui::aim_fov_colour);
        if (ui::aim_fov_circle) draw->AddCircle(ImVec2(mx, my), ui::aim_fov, fov_col, 64, 1.f);
        if (ui::aim_fov_origin) draw->AddCircleFilled(ImVec2(mx, my), 2.5f, fov_col);
    }
    const bool held = (GetAsyncKeyState(ui::silent_key) & 0x8000) != 0;
    if (!held || !snap || width < 2 || height < 2) {
        stuck = 0;
        roll_id = 0;
        raycast::clear(io);
        return;
    }
    std::uintptr_t ve = 0;
    if (!io.read(module + Offsets::VisualEngine::Pointer, ve) || ve < 0x10000) {
        raycast::clear(io);
        return;
    }
    float view[4][4]{};
    if (!io.read_bytes(ve + Offsets::VisualEngine::ViewMatrix, view, sizeof(view))) {
        raycast::clear(io);
        return;
    }
    float cx = 0.f, cy = 0.f, cz = 0.f;
    const bool have_cam = read_cam(io, module, cx, cy, cz);
    std::uint64_t local_team = 0;
    int local_color = 0;
    if (ui::aim_team || ui::hide_team) team_of(io, snap->local_player.instance, local_team, local_color);
    if (!ui::aim_stick) stuck = 0;

    float best = 1.0e9f;
    float tx = 0.f, ty = 0.f, tz = 0.f;
    float hx = 0.f, hy = 0.f;
    std::uint64_t best_id = 0;
    bool found = false;
    for (const auto& player : snap->players) {
        if (player.local) continue;
        if (ui::aim_death && player.max_health > 0.f && player.health <= 0.f) continue;
        if (ui::aim_team || ui::hide_team) {
            std::uint64_t team = 0;
            int color = 0;
            team_of(io, player.instance, team, color);
            if (local_team && team == local_team) continue;
            if (local_color && color == local_color) continue;
        }
        const std::uint64_t prim = part_prim(player, ui::silent_part);
        if (!prim) continue;
        float p[3]{};
        if (!io.read_bytes(prim + Offsets::Primitive::Position, p, sizeof(p))) continue;
        if (have_cam) {
            const float wx = p[0] - cx;
            const float wy = p[1] - cy;
            const float wz = p[2] - cz;
            const float meters = std::sqrt(wx * wx + wy * wy + wz * wz) * 0.28f;
            if (meters < ui::aim_dist_min || meters > ui::aim_dist_max) continue;
        }
        float sx = 0.f, sy = 0.f;
        if (!w2s(view, sw, sh, p[0], p[1], p[2], sx, sy)) continue;
        const float dx = sx - mx;
        const float dy = sy - my;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d > ui::aim_fov) continue;
        if (ui::aim_stick && stuck && player.instance == stuck) {
            tx = p[0];
            ty = p[1];
            tz = p[2];
            hx = sx;
            hy = sy;
            best_id = player.instance;
            found = true;
            break;
        }
        if (d < best) {
            best = d;
            tx = p[0];
            ty = p[1];
            tz = p[2];
            hx = sx;
            hy = sy;
            best_id = player.instance;
            found = true;
        }
    }
    if (ui::aim_stick) stuck = found ? best_id : 0;
    if (!found) {
        roll_id = 0;
        raycast::clear(io);
        return;
    }
    tx += ui::aim_pred_x;
    ty += ui::aim_pred_y;
    float psx = hx, psy = hy;
    w2s(view, sw, sh, tx, ty, tz, psx, psy);
    if (best_id != roll_id) {
        roll_id = best_id;
        unsigned r = (unsigned)GetTickCount() ^ (unsigned)best_id;
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        roll_ok = (int)(r % 100) < ui::aim_hitchance;
    }
    if (roll_ok) {
        raycast::aim(io, tx, ty, tz, cx, cy, cz, ui::silent_wallbang);
        last_t[0] = tx;
        last_t[1] = ty;
        last_t[2] = tz;
        last_cam[0] = cx;
        last_cam[1] = cy;
        last_cam[2] = cz;
        last_t_at = GetTickCount();
    } else raycast::clear(io);
    if (ui::aim_snap) draw->AddLine(ImVec2(mx, my), ImVec2(psx, psy), pack(ui::aim_snap_colour), 1.f);
}

}
