#include "overlay.h"

#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include "../ui/imgui_ui.h"
#include "../luavm/draw/draw.h"
#include "../luavm/game/render-step/render_step.h"
#include "../aim/silent/silent.h"
#include "../movement/infjump/infjump.h"
#include "../visuals/chams/engine_chams.h"
#include "../visuals/chams/native/native_chams.h"
#include "../visuals/world/world.h"
#include "../visuals/mesh/mesh_wire.h"
#include "../offsets/offsets.h"
#include "../../gui/imgui/imgui.h"

namespace cheat::render {
namespace {
constexpr wchar_t kClassName[] = L"CleanEspBaseOverlay";

struct Pick {
    unsigned long pid;
    HWND hwnd;
    int area;
};

BOOL CALLBACK pick_game(HWND hwnd, LPARAM lp) {
    auto* pick = reinterpret_cast<Pick*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != pick->pid || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, 64);
    if (_wcsicmp(cls, L"WINDOWSCLIENT") != 0 && _wcsicmp(cls, L"Roblox") != 0) return TRUE;
    RECT rc{};
    if (!GetClientRect(hwnd, &rc)) return TRUE;
    int area = (rc.right - rc.left) * (rc.bottom - rc.top);
    if (area < 200 * 150) return TRUE;
    if (area > pick->area) {
        pick->area = area;
        pick->hwnd = hwnd;
    }
    return TRUE;
}
constexpr float kCorners[8][3] = {
    {-1, -1, -1}, {1, -1, -1}, {-1, 1, -1}, {1, 1, -1},
    {-1, -1, 1}, {1, -1, 1}, {-1, 1, 1}, {1, 1, 1}
};

struct Frame {
    float r[3][3];
    float x, y, z;
};

struct Vec3 {
    float x, y, z;
};

void team_of(memory::ProcessReader& io, std::uint64_t inst, std::uint64_t& team, int& color) {
    team = 0;
    color = 0;
    if (!inst || !io.read(inst + Offsets::Player::Team, team) || team < 0x10000) {
        team = 0;
        return;
    }
    io.read(team + Offsets::Team::TeamColor, color);
}

bool brick_rgb(int n, float* o) {
    struct Brick { int n; unsigned char r, g, b; };
    static const Brick tab[] = {
        { 1, 242, 243, 243 }, { 5, 215, 197, 154 }, { 21, 196, 40, 28 }, { 23, 13, 105, 172 },
        { 24, 245, 205, 48 }, { 26, 27, 42, 53 }, { 28, 40, 127, 71 }, { 37, 75, 151, 75 },
        { 101, 110, 153, 202 }, { 104, 107, 50, 124 }, { 105, 218, 133, 65 }, { 119, 164, 189, 71 },
        { 135, 116, 134, 157 }, { 141, 39, 70, 45 }, { 192, 105, 64, 40 }, { 194, 163, 162, 165 },
        { 199, 99, 95, 98 }, { 208, 229, 228, 223 }, { 1001, 248, 248, 248 }, { 1004, 255, 0, 0 },
        { 1009, 255, 255, 0 }, { 1010, 0, 0, 255 }, { 1011, 0, 32, 96 }, { 1012, 33, 84, 185 },
        { 1013, 4, 175, 236 }, { 1014, 170, 85, 0 }, { 1015, 170, 0, 170 }, { 1016, 255, 102, 204 },
        { 1017, 255, 175, 0 }, { 1018, 18, 238, 212 }, { 1019, 0, 255, 255 }, { 1020, 0, 255, 0 },
        { 1021, 58, 125, 21 }, { 1023, 140, 91, 159 }, { 1031, 98, 37, 209 }, { 1032, 255, 0, 191 },
    };
    if (n <= 0 || n > 2000) return false;
    for (const Brick& b : tab) {
        if (b.n != n) continue;
        o[0] = b.r / 255.f;
        o[1] = b.g / 255.f;
        o[2] = b.b / 255.f;
        return true;
    }
    float h = n * 0.618034f;
    h = h - std::floor(h);
    const float c = 0.85f;
    const float x = c * (1.f - std::fabs(std::fmod(h * 6.f, 2.f) - 1.f));
    const int i = (int)(h * 6.f) % 6;
    float r = 0.f, g = 0.f, b = 0.f;
    if (i == 0) { r = c; g = x; }
    else if (i == 1) { r = x; g = c; }
    else if (i == 2) { g = c; b = x; }
    else if (i == 3) { g = x; b = c; }
    else if (i == 4) { r = x; b = c; }
    else { r = c; b = x; }
    o[0] = r + 0.15f;
    o[1] = g + 0.15f;
    o[2] = b + 0.15f;
    return true;
}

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
}

Overlay::Overlay(cache::SnapshotStore& store) : store_(store) {}

Overlay::~Overlay() { stop(); }

bool Overlay::start() {
    if (running_.exchange(true)) return true;
    thread_ = std::thread(&Overlay::run, this);
    return true;
}

void Overlay::stop() {
    if (!running_.exchange(false)) return;
    if (hwnd_) PostMessageW(reinterpret_cast<HWND>(hwnd_), WM_CLOSE, 0, 0);
    if (thread_.joinable()) thread_.join();
}

bool Overlay::create_window() {
    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, reinterpret_cast<WNDPROC>(window_proc), 0, 0, GetModuleHandleW(nullptr), nullptr, nullptr, nullptr, nullptr, kClassName, nullptr};
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    hwnd_ = reinterpret_cast<HWND__*>(CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT,
        kClassName, L"Clean ESP Base", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr));
    if (!hwnd_) return false;
    SetLayeredWindowAttributes(reinterpret_cast<HWND>(hwnd_), 0, 255, LWA_ALPHA);
    MARGINS margins{ -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(reinterpret_cast<HWND>(hwnd_), &margins);
    return true;
}

bool Overlay::sync_to_roblox() {
    HWND self = reinterpret_cast<HWND>(hwnd_);
    if (!view_reader_.attached()) {
        view_reader_.attach(L"RobloxPlayerBeta.exe");
        module_base_ = view_reader_.module_base(L"RobloxPlayerBeta.exe");
    }
    HWND game = FindWindowW(L"WINDOWSCLIENT", L"Roblox");
    if (!game) game = FindWindowW(L"WINDOWSCLIENT", nullptr);
    if (!game) {
        Pick pick{view_reader_.process_id(), nullptr, 0};
        if (pick.pid) EnumWindows(pick_game, reinterpret_cast<LPARAM>(&pick));
        game = pick.hwnd;
    }
    if (!game || IsIconic(game)) return false;
    RECT rc{};
    if (!GetClientRect(game, &rc)) return false;
    POINT origin{0, 0};
    ClientToScreen(game, &origin);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w < 1 || h < 1) return false;
    if (GetWindow(self, GW_OWNER) != game)
        SetWindowLongPtrW(self, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
    SetWindowPos(self, HWND_TOP, origin.x, origin.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (w != client_w_ || h != client_h_) {
        client_w_ = w;
        client_h_ = h;
        renderer_.resize(w, h);
    }
    return true;
}

void Overlay::run() {
    if (!create_window() || !renderer_.init(hwnd_)) { running_ = false; return; }
    view_reader_.attach(L"RobloxPlayerBeta.exe");
    module_base_ = view_reader_.module_base(L"RobloxPlayerBeta.exe");
    ui::initialize(renderer_.device(), renderer_.context(), reinterpret_cast<HWND>(hwnd_));
    chams::start(store_);
    chams::native::start(store_);
    world::start();
    MSG msg{};
    using clock = std::chrono::steady_clock;
    const auto frame = std::chrono::duration_cast<clock::duration>(std::chrono::duration<long long, std::ratio<1, 240>>{1});
    auto next = clock::now();
    while (running_) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); if (msg.message == WM_QUIT) running_ = false; }
        sync_to_roblox();
        luavm::render_step::tick(module_base_);
        luavm::draw::tick(view_reader_, module_base_, client_w_, client_h_, reinterpret_cast<HWND>(hwnd_));
        luavm::draw::pump();
        renderer_.begin_frame();
        ui::begin_frame();
        silent::tick(view_reader_, module_base_, client_w_, client_h_, store_.read().get());
        infjump::tick(view_reader_, store_.read().get());
        draw_boxes();
        mesh_wire::draw(view_reader_, module_base_, static_cast<float>(client_w_), static_cast<float>(client_h_));
        luavm::draw::render(ImGui::GetBackgroundDrawList());
        render_gui();
        ui::end_frame();
        renderer_.end_frame();
        renderer_.present();
        next += frame;
        if (clock::now() > next) next = clock::now();
        while (clock::now() < next)
            ;
    }
    world::stop();
    chams::native::stop();
    chams::stop();
    ui::shutdown();
    renderer_.shutdown();
    DestroyWindow(reinterpret_cast<HWND>(hwnd_));
    hwnd_ = nullptr;
}

void Overlay::draw_boxes() {
    if ((!ui::boxes && !ui::name && !ui::distance && !ui::healthbar && !ui::skeleton && !ui::flags && !ui::gun_example) || !module_base_) return;
    const auto snapshot = store_.read();
    if (!snapshot) return;
    std::uintptr_t ve = 0;
    if (!view_reader_.read(module_base_ + Offsets::VisualEngine::Pointer, ve) || ve < 0x10000) return;
    float view[4][4]{};
    if (!view_reader_.read(ve + Offsets::VisualEngine::ViewMatrix, view)) return;
    const float sw = static_cast<float>(client_w_);
    const float sh = static_cast<float>(client_h_);
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    float lx = 0.f, ly = 0.f, lz = 0.f;
    bool have_local = false;
    if (ui::distance) {
        std::uint64_t local_root = snapshot->local_player.root;
        if (!local_root) {
            for (const auto& p : snapshot->players) {
                if (p.local && p.root) { local_root = p.root; break; }
            }
        }
        Vec3 local{};
        if (local_root && view_reader_.read(local_root + Offsets::Primitive::Position, local)) {
            lx = local.x;
            ly = local.y;
            lz = local.z;
            have_local = true;
        }
    }
    auto ink = [](ImFont* font, float size, const char* text, float& top, float& bot) {
        top = size;
        bot = 0.f;
        ImFontBaked* baked = font->GetFontBaked(size);
        float scale = baked->Size > 0.f ? size / baked->Size : 1.f;
        const unsigned char* s = reinterpret_cast<const unsigned char*>(text);
        bool any = false;
        while (*s) {
            unsigned int c;
            if (*s < 0x80) c = *s++;
            else if ((*s & 0xE0) == 0xC0 && s[1]) { c = (*s++ & 0x1F) << 6; c |= *s++ & 0x3F; }
            else if ((*s & 0xF0) == 0xE0 && s[1] && s[2]) { c = (*s++ & 0x0F) << 12; c |= (*s++ & 0x3F) << 6; c |= *s++ & 0x3F; }
            else if (s[1] && s[2] && s[3]) { c = (*s++ & 0x07) << 18; c |= (*s++ & 0x3F) << 12; c |= (*s++ & 0x3F) << 6; c |= *s++ & 0x3F; }
            else break;
            ImFontGlyph* g = baked->FindGlyph((ImWchar)c);
            if (!g || !g->Visible) continue;
            any = true;
            float y0g = g->Y0 * scale;
            float y1g = g->Y1 * scale;
            if (y0g < top) top = y0g;
            if (y1g > bot) bot = y1g;
        }
        if (!any) { top = 0.f; bot = size; }
    };
    std::uint64_t local_inst = snapshot->local_player.instance;
    std::uint64_t local_team = 0;
    int local_color = 0;
    if (!local_inst) {
        for (const auto& p : snapshot->players)
            if (p.local) { local_inst = p.instance; break; }
    }
    if (ui::hide_team || ui::team_colors) team_of(view_reader_, local_inst, local_team, local_color);
    for (const auto& player : snapshot->players) {
        if (player.local || player.parts.empty()) continue;
        view_reader_.read(ve + Offsets::VisualEngine::ViewMatrix, view);
        std::uint64_t team = 0;
        int tcol = 0;
        if (ui::hide_team || ui::team_colors) team_of(view_reader_, player.instance, team, tcol);
        if (ui::hide_team && ((local_team && team == local_team) || (local_color && tcol == local_color))) continue;
        float brick[3]{};
        const bool use_team = ui::team_colors && brick_rgb(tcol, brick);
        if (ui::skeleton) {
            const float* sc = use_team ? brick : ui::skeleton_colour;
            ImU32 col = IM_COL32((int)(sc[0] * 255.f), (int)(sc[1] * 255.f), (int)(sc[2] * 255.f), (int)(ui::skeleton_colour[3] * 255.f));
            struct Bone { bool ok = false; float x = 0, y = 0, z = 0, r[3][3]{}, sy = 2.f; };
            struct Pt { bool ok = false; ImVec2 p{}; };
            auto load = [&](const char* name, Bone& b) {
                b.ok = false;
                const cache::Part* part = nullptr;
                for (const auto& p : player.parts) if (p.name == name) { part = &p; break; }
                if (!part) return;
                Frame fr{};
                if (!view_reader_.read(part->primitive + Offsets::Primitive::Rotation, fr)) return;
                b.x = fr.x; b.y = fr.y; b.z = fr.z;
                for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) b.r[i][j] = fr.r[i][j];
                b.sy = part->size[1];
                b.ok = true;
            };
            auto proj = [&](const Bone& b, float oy) {
                Pt pt;
                if (!b.ok) return pt;
                float sx = 0.f, sy = 0.f;
                if (!w2s(view, sw, sh, b.x + b.r[0][1] * oy, b.y + b.r[1][1] * oy, b.z + b.r[2][1] * oy, sx, sy)) return pt;
                pt.ok = true;
                pt.p = ImVec2(std::round(sx), std::round(sy));
                return pt;
            };
            auto seg = [&](const Pt& a, const Pt& b) { if (a.ok && b.ok) draw->AddLine(a.p, b.p, col, 1.f); };
            Bone head{}, upper{}, lower{}, torso{};
            load("UpperTorso", upper);
            load("LowerTorso", lower);
            load("Head", head);
            if (upper.ok && lower.ok) {
                Bone lua{}, lla{}, lh{}, rua{}, rla{}, rh{}, lul{}, lll{}, lf{}, rul{}, rll{}, rf{};
                load("LeftUpperArm", lua); load("LeftLowerArm", lla); load("LeftHand", lh);
                load("RightUpperArm", rua); load("RightLowerArm", rla); load("RightHand", rh);
                load("LeftUpperLeg", lul); load("LeftLowerLeg", lll); load("LeftFoot", lf);
                load("RightUpperLeg", rul); load("RightLowerLeg", rll); load("RightFoot", rf);
                Pt ut = proj(upper, upper.sy * 0.1f);
                Pt lt = proj(lower, 0.f);
                seg(proj(head, 0.f), ut);
                seg(ut, lt);
                seg(ut, proj(lua, 0.f)); seg(proj(lua, 0.f), proj(lla, 0.f)); seg(proj(lla, 0.f), proj(lh, 0.f));
                seg(ut, proj(rua, 0.f)); seg(proj(rua, 0.f), proj(rla, 0.f)); seg(proj(rla, 0.f), proj(rh, 0.f));
                seg(lt, proj(lul, 0.f)); seg(proj(lul, 0.f), proj(lll, 0.f)); seg(proj(lll, 0.f), proj(lf, 0.f));
                seg(lt, proj(rul, 0.f)); seg(proj(rul, 0.f), proj(rll, 0.f)); seg(proj(rll, 0.f), proj(rf, 0.f));
            } else {
                Bone la{}, ra{}, ll{}, rl{};
                load("Torso", torso);
                load("Left Arm", la); load("Right Arm", ra);
                load("Left Leg", ll); load("Right Leg", rl);
                float arm = la.sy * 0.30f;
                float leg = ll.sy * 0.35f;
                Pt top = proj(torso, torso.sy * 0.275f);
                Pt bot = proj(torso, -torso.sy * 0.4f);
                seg(proj(head, 0.f), top);
                seg(top, bot);
                seg(top, proj(la, arm)); seg(top, proj(ra, arm));
                seg(proj(la, arm), proj(la, -arm)); seg(proj(ra, arm), proj(ra, -arm));
                seg(bot, proj(ll, leg)); seg(bot, proj(rl, leg));
                seg(proj(ll, leg), proj(ll, -leg)); seg(proj(rl, leg), proj(rl, -leg));
            }
        }
        float min_x = FLT_MAX, min_y = FLT_MAX, max_x = -FLT_MAX, max_y = -FLT_MAX;
        bool hit = false;
        for (const auto& part : player.parts) {
            Frame fr{};
            if (!view_reader_.read(part.primitive + Offsets::Primitive::Rotation, fr)) continue;
            const float hx = part.size[0] * 0.5f;
            const float hy = part.size[1] * 0.5f;
            const float hz = part.size[2] * 0.5f;
            const float bx[3] = {fr.r[0][0], fr.r[1][0], fr.r[2][0]};
            const float by[3] = {fr.r[0][1], fr.r[1][1], fr.r[2][1]};
            const float bz[3] = {fr.r[0][2], fr.r[1][2], fr.r[2][2]};
            for (const auto& lc : kCorners) {
                float wx = fr.x + bx[0] * (hx * lc[0]) + by[0] * (hy * lc[1]) + bz[0] * (hz * lc[2]);
                float wy = fr.y + bx[1] * (hx * lc[0]) + by[1] * (hy * lc[1]) + bz[1] * (hz * lc[2]);
                float wz = fr.z + bx[2] * (hx * lc[0]) + by[2] * (hy * lc[1]) + bz[2] * (hz * lc[2]);
                float sx = 0.f, sy = 0.f;
                if (!w2s(view, sw, sh, wx, wy, wz, sx, sy)) continue;
                hit = true;
                if (sx < min_x) min_x = sx;
                if (sy < min_y) min_y = sy;
                if (sx > max_x) max_x = sx;
                if (sy > max_y) max_y = sy;
            }
        }
        if (!hit || max_x - min_x < 2.f || max_y - min_y < 2.f) continue;
        const float x0 = std::round(min_x) - 2.f;
        const float y0 = std::round(min_y) - 2.f;
        const float x1 = std::round(max_x) + 2.f;
        const float y1 = std::round(max_y) + 2.f;
        const ImU32 black = IM_COL32(1, 1, 1, 255);
        auto pack = [](const float* c) {
            return IM_COL32((int)(c[0] * 255.f), (int)(c[1] * 255.f), (int)(c[2] * 255.f), (int)(c[3] * 255.f));
        };
        float box_src[4] = { ui::box_colour[0], ui::box_colour[1], ui::box_colour[2], ui::box_colour[3] };
        if (use_team) { box_src[0] = brick[0]; box_src[1] = brick[1]; box_src[2] = brick[2]; }
        const ImU32 box_col = pack(box_src);
        const ImU32 name_col = pack(ui::name_colour);
        const ImU32 dist_col = pack(ui::distance_colour);
        if (ui::boxes) {
            auto stroke = [&](float a, float b, float c, float d, ImU32 col) {
                draw->AddRectFilled(ImVec2(a, b), ImVec2(c, b + 1.f), col);
                draw->AddRectFilled(ImVec2(a, d - 1.f), ImVec2(c, d), col);
                draw->AddRectFilled(ImVec2(a, b + 1.f), ImVec2(a + 1.f, d - 1.f), col);
                draw->AddRectFilled(ImVec2(c - 1.f, b + 1.f), ImVec2(c, d - 1.f), col);
            };
            if (ui::box_type == 0) {
                stroke(x0 - 1.f, y0 - 1.f, x1 + 1.f, y1 + 1.f, black);
                stroke(x0, y0, x1, y1, box_col);
                stroke(x0 + 1.f, y0 + 1.f, x1 - 1.f, y1 - 1.f, black);
            } else {
                float lx = std::round((x1 - x0) / 4.f);
                float ly = std::round((y1 - y0) / 5.f);
                if (lx < 1.f) lx = 1.f;
                if (ly < 1.f) ly = 1.f;
                auto corner = [&](float x, float y, float sx, float sy) {
                    float hx = sx > 0.f ? x : x - (lx - 1.f);
                    float vy = sy > 0.f ? y : y - (ly - 1.f);
                    draw->AddRectFilled(ImVec2(hx, y), ImVec2(hx + lx, y + 1.f), box_col);
                    draw->AddRectFilled(ImVec2(x, vy), ImVec2(x + 1.f, vy + ly), box_col);
                    float ohx = hx - 1.f;
                    float ohy = sy > 0.f ? y - 1.f : y + 1.f;
                    draw->AddRectFilled(ImVec2(ohx, ohy), ImVec2(ohx + lx + 2.f, ohy + 1.f), black);
                    float ovx = sx > 0.f ? x - 1.f : x + 1.f;
                    float ovy = vy - 1.f;
                    draw->AddRectFilled(ImVec2(ovx, ovy), ImVec2(ovx + 1.f, ovy + ly + 2.f), black);
                    float ihx = sx > 0.f ? x + 1.f : x - lx;
                    float ihy = sy > 0.f ? y + 1.f : y - 1.f;
                    draw->AddRectFilled(ImVec2(ihx, ihy), ImVec2(ihx + lx, ihy + 1.f), black);
                    float ivx = sx > 0.f ? x + 1.f : x - 1.f;
                    float ivy = sy > 0.f ? y + 1.f : y - ly;
                    draw->AddRectFilled(ImVec2(ivx, ivy), ImVec2(ivx + 1.f, ivy + ly), black);
                    float tx = sx > 0.f ? hx + lx : hx - 1.f;
                    float ty = sy > 0.f ? vy + ly : vy - 1.f;
                    draw->AddRectFilled(ImVec2(tx, y), ImVec2(tx + 1.f, y + 1.f), black);
                    draw->AddRectFilled(ImVec2(x, ty), ImVec2(x + 1.f, ty + 1.f), black);
                };
                corner(x0, y0, 1.f, 1.f);
                corner(x1 - 1.f, y0, -1.f, 1.f);
                corner(x0, y1 - 1.f, 1.f, -1.f);
                corner(x1 - 1.f, y1 - 1.f, -1.f, -1.f);
            }
        }
        if (ui::healthbar) {
            const float bx0 = x0 - 5.f;
            const float bx1 = x0 - 3.f;
            const float bh = y1 - y0;
            float ratio = 0.f;
            if (player.max_health > 0.f) ratio = player.health / player.max_health;
            if (ratio < 0.f) ratio = 0.f;
            if (ratio > 1.f) ratio = 1.f;
            const float fy0 = y1 - bh * ratio;
            const ImU32 hp = pack(ui::health_colour);
            const ImU32 hp_top = IM_COL32(255, 255, 255, (int)(ui::health_colour[3] * 255.f));
            draw->AddRectFilled(ImVec2(bx0, y0), ImVec2(bx1, y1), IM_COL32(8, 8, 8, 255));
            auto mix = [](ImU32 a, ImU32 b, float t) {
                auto ch = [](ImU32 c, int s) { return (c >> s) & 255; };
                if (t < 0.f) t = 0.f;
                if (t > 1.f) t = 1.f;
                return IM_COL32(
                    (int)(ch(a, 0) + (ch(b, 0) - ch(a, 0)) * t),
                    (int)(ch(a, 8) + (ch(b, 8) - ch(a, 8)) * t),
                    (int)(ch(a, 16) + (ch(b, 16) - ch(a, 16)) * t),
                    (int)(ch(a, 24) + (ch(b, 24) - ch(a, 24)) * t));
            };
            if (bh > 0.f && y1 > fy0) {
                float t = (fy0 - y0) / bh;
                ImU32 top = mix(hp_top, hp, t);
                draw->AddRectFilledMultiColor(ImVec2(bx0, fy0), ImVec2(bx1, y1), top, top, hp, hp);
            }
            auto stroke = [&](float a, float b, float c, float d, ImU32 col) {
                draw->AddRectFilled(ImVec2(a, b), ImVec2(c, b + 1.f), col);
                draw->AddRectFilled(ImVec2(a, d - 1.f), ImVec2(c, d), col);
                draw->AddRectFilled(ImVec2(a, b + 1.f), ImVec2(a + 1.f, d - 1.f), col);
                draw->AddRectFilled(ImVec2(c - 1.f, b + 1.f), ImVec2(c, d - 1.f), col);
            };
            stroke(bx0 - 1.f, y0 - 1.f, bx1 + 1.f, y1 + 1.f, black);
        }
        bool name_over = false;
        ImFont* name_face = ui::name_font == 0 ? ui::verdana_bold : ui::tahoma_bold;
        if (!name_face) name_face = ui::tahoma_bold;
        if (ui::name && name_face && (ui::name_user || ui::name_display)) {
            std::string text;
            if (ui::name_user) text = player.username;
            if (ui::name_display) {
                if (!text.empty() && !player.display_name.empty()) text += " - ";
                text += player.display_name;
            }
            if (!text.empty()) {
                const float size = 13.f;
                ImVec2 ts = name_face->CalcTextSizeA(size, FLT_MAX, 0.f, text.c_str());
                float top = 0.f, bot = 0.f;
                ink(name_face, size, text.c_str(), top, bot);
                float tx = std::round((x0 + x1 - ts.x) * 0.5f);
                float ty = std::round((y0 - 1.f) - 2.f - bot);
                if (tx + ts.x + 1.f > x1 + 2.f) name_over = true;
                ImU32 shade = IM_COL32(1, 1, 1, (int)(ui::name_colour[3] * 255.f));
                if (ui::name_outline == 0)
                    draw->AddText(name_face, size, ImVec2(tx + 1.f, ty + 1.f), shade, text.c_str());
                else {
                    const int off[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };
                    for (const auto& o : off)
                        draw->AddText(name_face, size, ImVec2(tx + (float)o[0], ty + (float)o[1]), shade, text.c_str());
                }
                draw->AddText(name_face, size, ImVec2(tx, ty), name_col, text.c_str());
            }
        }
        float under = y1;
        if (ui::distance && have_local) {
            std::uint64_t root = player.root;
            if (!root && !player.parts.empty()) root = player.parts[0].primitive;
            ImFont* font = ui::distance_font ? ui::distance_font : ui::tahoma_bold;
            Vec3 pos{};
            if (root && font && view_reader_.read(root + Offsets::Primitive::Position, pos)) {
                float dx = pos.x - lx;
                float dy = pos.y - ly;
                float dz = pos.z - lz;
                float studs = std::sqrt(dx * dx + dy * dy + dz * dz);
                float shown = ui::distance_unit == 1 ? studs * 0.28f : studs;
                char text[24];
                std::snprintf(text, sizeof(text), "%d %s", (int)std::round(shown), ui::distance_unit == 1 ? "meters" : "studs");
                const float size = 12.f;
                ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, text);
                float top = 0.f, bot = 0.f;
                ink(font, size, text, top, bot);
                float tx = std::round((x0 + x1 - ts.x) * 0.5f);
                float ty = std::round(y1 + 2.f - top);
                under = ty + bot;
                draw->AddText(font, size, ImVec2(tx + 1.f, ty + 1.f), IM_COL32(1, 1, 1, (int)(ui::distance_colour[3] * 255.f)), text);
                draw->AddText(font, size, ImVec2(tx, ty), dist_col, text);
            }
        }
        if (ui::flags && (ui::flag_rig || ui::flag_speed || ui::flag_health)) {
            ImFont* font = ui::distance_font ? ui::distance_font : ui::tahoma_bold;
            if (font) {
                const float size = ui::distance_font ? 12.f : 13.f;
                float next = y0 - 1.f + (name_over ? 1.f : 0.f);
                auto line = [&](const char* text) {
                    float top = 0.f, bot = 0.f;
                    ink(font, size, text, top, bot);
                    float left = 0.f;
                    ImFontBaked* baked = font->GetFontBaked(size);
                    float scale = baked->Size > 0.f ? size / baked->Size : 1.f;
                    ImFontGlyph* g = baked->FindGlyph((ImWchar)(unsigned char)text[0]);
                    if (g && g->Visible) left = g->X0 * scale;
                    float tx = std::round(x1 + 2.f - left);
                    float ty = std::round(next - top);
                    draw->AddText(font, size, ImVec2(tx + 1.f, ty + 1.f), IM_COL32(1, 1, 1, 255), text);
                    draw->AddText(font, size, ImVec2(tx, ty), IM_COL32(255, 255, 255, 255), text);
                    next = ty + bot + 2.f;
                };
                if (ui::flag_rig) {
                    bool r15 = false;
                    for (const auto& part : player.parts) {
                        if (part.name == "UpperTorso" || part.name == "LeftUpperArm" || part.name == "LeftHand") { r15 = true; break; }
                    }
                    line(r15 ? "R15" : "R6");
                }
                if (ui::flag_speed) {
                    std::uint64_t root = player.root;
                    if (!root && !player.parts.empty()) root = player.parts[0].primitive;
                    Vec3 vel{};
                    if (root && view_reader_.read(root + Offsets::Primitive::AssemblyLinearVelocity, vel)) {
                        float spd = std::sqrt(vel.x * vel.x + vel.z * vel.z);
                        if (ui::distance_unit == 1) spd *= 0.28f;
                        char text[24];
                        std::snprintf(text, sizeof(text), "%d %s", (int)std::round(spd), ui::distance_unit == 1 ? "meters" : "studs");
                        line(text);
                    }
                }
                if (ui::flag_health) {
                    char text[24];
                    std::snprintf(text, sizeof(text), "%d hp", (int)std::round(player.health));
                    line(text);
                }
            }
        }
        if (ui::gun_example) {
            struct Gun { const char* icon; const char* name; };
            static const Gun guns[] = {
                {"A", "deagle"}, {"B", "elite"}, {"C", "fiveseven"}, {"D", "glock"}, {"E", "p2000"},
                {"F", "p250"}, {"G", "usp"}, {"H", "tec9"}, {"I", "cz75"}, {"J", "revolver"},
                {"K", "mac10"}, {"L", "ump45"}, {"M", "bizon"}, {"N", "mp7"}, {"O", "mp9"},
                {"P", "p90"}, {"Q", "galil"}, {"R", "famas"}, {"S", "m4a4"}, {"T", "m4a1"},
                {"U", "aug"}, {"V", "sg553"}, {"W", "ak47"}, {"X", "g3sg1"}, {"Y", "scar20"},
                {"Z", "awp"}, {"a", "ssg08"}, {"b", "xm1014"}, {"c", "sawedoff"}, {"d", "mag7"},
                {"e", "nova"}, {"f", "negev"}, {"g", "m249"},
            };
            const Gun& gun = guns[((player.instance >> 4) * 0x9E3779B1u) % (sizeof(guns) / sizeof(guns[0]))];
            float next = under + 2.f;
            auto row = [&](ImFont* font, float size, const char* text) {
                if (!font || !text[0]) return;
                ImFontBaked* baked = font->GetFontBaked(size);
                float scale = baked->Size > 0.f ? size / baked->Size : 1.f;
                float left = 0.f, right = 0.f, top = 0.f, bot = 0.f, pen = 0.f;
                bool any = false;
                for (const unsigned char* s = reinterpret_cast<const unsigned char*>(text); *s; ++s) {
                    ImFontGlyph* g = baked->FindGlyph((ImWchar)*s);
                    if (!g) continue;
                    float x0g = pen + g->X0 * scale;
                    float x1g = pen + g->X1 * scale;
                    float y0g = g->Y0 * scale;
                    float y1g = g->Y1 * scale;
                    if (!any) { left = x0g; right = x1g; top = y0g; bot = y1g; any = true; }
                    else {
                        if (x0g < left) left = x0g;
                        if (x1g > right) right = x1g;
                        if (y0g < top) top = y0g;
                        if (y1g > bot) bot = y1g;
                    }
                    pen += g->AdvanceX * scale;
                }
                if (!any) return;
                float tx = std::round((x0 + x1) * 0.5f - (left + right) * 0.5f);
                float ty = std::round(next - top);
                draw->AddText(font, size, ImVec2(tx + 1.f, ty + 1.f), IM_COL32(1, 1, 1, 255), text);
                draw->AddText(font, size, ImVec2(tx, ty), IM_COL32(255, 255, 255, 255), text);
                next = ty + bot + 2.f;
            };
            if (ui::gun_draw != 1) row(ui::gun_icon, 48.f, gun.icon);
            if (ui::gun_draw != 0) row(ui::pixel_font, 10.f, gun.name);
        }
    }
}

void Overlay::render_gui() {
    static bool open = false;
    static bool held = false;
    bool down = (GetAsyncKeyState(VK_DELETE) & 0x8000) != 0;
    if (down && !held && !ui::typing)
        open = !open;
    held = down;
    static bool was_open = false;
    if (open != was_open) {
        LONG ex = GetWindowLongW(reinterpret_cast<HWND>(hwnd_), GWL_EXSTYLE);
        if (open) ex &= ~WS_EX_TRANSPARENT;
        else ex |= WS_EX_TRANSPARENT;
        ex |= WS_EX_LAYERED;
        SetWindowLongW(reinterpret_cast<HWND>(hwnd_), GWL_EXSTYLE, ex);
        MARGINS margins{ -1, -1, -1, -1 };
        DwmExtendFrameIntoClientArea(reinterpret_cast<HWND>(hwnd_), &margins);
        SetWindowPos(reinterpret_cast<HWND>(hwnd_), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        was_open = open;
    }
    if (open)
        ui::render();
    else
        ui::typing = false;
}

long __stdcall Overlay::window_proc(HWND__* hwnd, unsigned int message, unsigned long long wparam, long long lparam) {
    if (ui::handle_message(reinterpret_cast<HWND>(hwnd), message, wparam, lparam)) return 1;
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(reinterpret_cast<HWND>(hwnd), message, static_cast<WPARAM>(wparam), static_cast<LPARAM>(lparam));
}
} // namespace cheat::render
