#pragma once

#include "../../../offsets/offsets.h"

#include <cstddef>
#include <cstdint>

namespace cheat::chams::native {

constexpr int k_slot_create_buf = Offsets::D3D11Device::CreateBuffer;
constexpr int k_slot_create_ps = Offsets::D3D11Device::CreatePixelShader;
constexpr int k_slot_create_blend = Offsets::D3D11Device::CreateBlendState;
constexpr int k_slot_create_dss = Offsets::D3D11Device::CreateDepthStencilState;
constexpr int k_slot_psset = Offsets::D3D11Context::PSSetShader;
constexpr int k_slot_omset = Offsets::D3D11Context::OMSetRenderTargets;
constexpr int k_slot_omget = Offsets::D3D11Context::OMGetRenderTargets;
constexpr int k_slot_pscb = Offsets::D3D11Context::PSSetConstantBuffers;
constexpr int k_slot_blendset = Offsets::D3D11Context::OMSetBlendState;
constexpr int k_slot_dssset = Offsets::D3D11Context::OMSetDepthStencilState;
constexpr int k_slot_update = Offsets::D3D11Context::UpdateSubresource;
constexpr int k_slot_psget = Offsets::D3D11Context::PSGetShader;
constexpr int k_slot_blendget = Offsets::D3D11Context::OMGetBlendState;
constexpr int k_slot_dssget = Offsets::D3D11Context::OMGetDepthStencilState;
constexpr int k_slot_present = Offsets::DxgiSwapChain::Present;
constexpr int k_slot_dc_draw = Offsets::DeviceContextD3D11::DrawSlot;
constexpr int k_vt_cap = 510;

constexpr std::uint32_t k_cmd_ps = 2;
constexpr std::uint32_t k_cmd_buf = 4;
constexpr std::uint32_t k_cmd_blend = 5;
constexpr std::uint32_t k_cmd_dss = 7;

constexpr int k_max_targets = 512;
constexpr int k_max_ents = 256;
constexpr int k_ent_budget = 2048;

#pragma pack(push, 8)
struct FrameCB {
    float vp[16];
    float cam[3];
    float time;
    int mode;
    float pad[3];
};
static_assert(sizeof(FrameCB) == 96);

struct RemoteState {
    std::uint32_t enabled;
    std::uint32_t cmd;
    std::uint32_t ready;
    std::uint32_t ngeom;
    std::uint64_t device;
    std::uint64_t ctx;
    std::uint64_t orig_present;
    std::uint64_t orig_draw;
    std::uint64_t vs;
    std::uint64_t ps;
    std::uint64_t il;
    std::uint64_t cb;
    std::uint64_t cb1;
    std::uint64_t blend;
    std::uint64_t raster;
    std::uint64_t dss;
    std::uint64_t last_rtv;
    std::uint64_t chain;
    std::uint64_t bytecode;
    std::uint64_t bytecode_len;
    std::uint64_t out_res;
    std::uint64_t init_sys;
    std::uint64_t geoms;
    std::uint32_t entered;
    std::uint32_t draws;
    std::uint32_t creates;
    std::uint32_t busy;
    std::uint32_t stage;
    std::uint32_t il_count;
    FrameCB frame;
    std::uint64_t fn_create_vs;
    std::uint64_t fn_create_ps;
    std::uint64_t fn_create_il;
    std::uint64_t fn_create_buf;
    std::uint64_t fn_create_blend;
    std::uint64_t fn_create_raster;
    std::uint64_t fn_create_dss;
    std::uint64_t fn_vsset;
    std::uint64_t fn_psset;
    std::uint64_t fn_ilset;
    std::uint64_t fn_vbset;
    std::uint64_t fn_ibset;
    std::uint64_t fn_topo;
    std::uint64_t fn_omset;
    std::uint64_t fn_omget;
    std::uint64_t fn_blendset;
    std::uint64_t fn_dssset;
    std::uint64_t fn_rsset;
    std::uint64_t fn_vscb;
    std::uint64_t fn_pscb;
    std::uint64_t fn_update;
    std::uint64_t fn_drawidx;
    std::uint64_t dc;
    std::uint64_t fn_psget;
    std::uint64_t fn_dssget;
    std::uint64_t fn_blendget;
    std::uint64_t ret_wrap;
    std::uint64_t ret_ent;
};
#pragma pack(pop)

static_assert(offsetof(RemoteState, cmd) == 0x04);
static_assert(offsetof(RemoteState, device) == 0x10);
static_assert(offsetof(RemoteState, orig_present) == 0x20);
static_assert(offsetof(RemoteState, orig_draw) == 0x28);
static_assert(offsetof(RemoteState, vs) == 0x30);
static_assert(offsetof(RemoteState, last_rtv) == 0x70);
static_assert(offsetof(RemoteState, chain) == 0x78);
static_assert(offsetof(RemoteState, bytecode) == 0x80);
static_assert(offsetof(RemoteState, geoms) == 0xA0);
static_assert(offsetof(RemoteState, entered) == 0xA8);
static_assert(offsetof(RemoteState, busy) == 0xB4);
static_assert(offsetof(RemoteState, frame) == 0xC0);
static_assert(offsetof(RemoteState, fn_create_vs) == 0x120);
static_assert(offsetof(RemoteState, fn_omget) == 0x190);
static_assert(offsetof(RemoteState, fn_vscb) == 0x1B0);
static_assert(offsetof(RemoteState, fn_pscb) == 0x1B8);
static_assert(offsetof(RemoteState, fn_update) == 0x1C0);
static_assert(offsetof(RemoteState, fn_drawidx) == 0x1C8);
static_assert(offsetof(RemoteState, dc) == 0x1D0);
static_assert(offsetof(RemoteState, fn_psget) == 0x1D8);
static_assert(offsetof(RemoteState, fn_dssget) == 0x1E0);
static_assert(offsetof(RemoteState, fn_blendget) == 0x1E8);
static_assert(offsetof(RemoteState, ret_wrap) == 0x1F0);
static_assert(offsetof(RemoteState, ret_ent) == 0x1F8);
static_assert(sizeof(RemoteState) == 0x200);

constexpr std::size_t k_ext = 0x400;
// Ext.reserved. the farther depth state, 0 when the visible split is off
constexpr std::size_t k_hide_dss = k_ext + 0x08;
// second color, then a 48 byte constant scratch the draw thunk owns
constexpr std::size_t k_hide_col = k_ext + 0x40;
constexpr std::size_t k_hide_scratch = k_ext + 0x60;
constexpr std::uint32_t k_flag_fill = 1;
constexpr std::uint32_t k_flag_mask = 2;
constexpr std::uint32_t k_flag_mask_dead = 4;

struct Ext {
    std::uint64_t list;
    std::uint64_t reserved;
    std::uint32_t flags;
    std::uint32_t mask_w;
    std::uint32_t mask_h;
    std::uint32_t pad;
    std::uint64_t mask_rtv;
    std::uint64_t mask_ps;
    std::uint64_t fn_rsget;
    std::uint32_t mask_draws;
};

static_assert(offsetof(Ext, list) == 0x00);
static_assert(offsetof(Ext, flags) == 0x10);
static_assert(offsetof(Ext, mask_w) == 0x14);
static_assert(offsetof(Ext, mask_h) == 0x18);
static_assert(offsetof(Ext, mask_rtv) == 0x20);
static_assert(offsetof(Ext, mask_ps) == 0x28);
static_assert(offsetof(Ext, fn_rsget) == 0x30);
static_assert(offsetof(Ext, mask_draws) == 0x38);

constexpr std::size_t k_list_head = 0x10;
constexpr std::size_t k_entry = 0x48;
constexpr std::uint32_t k_arg_load = 1;
constexpr std::uint32_t k_skip_null = 0x10000;
constexpr std::uint32_t k_virtual = 0x20000;
constexpr std::uint32_t k_poke64 = 0x40000;
constexpr std::uint32_t k_poke32 = 0x80000;
// guard entry: a0 is an address, a1 the expected qword, a2 how many following entries to skip on a mismatch
constexpr std::uint32_t k_guard = 0x100000;

struct Entry {
    std::uint64_t fn;
    std::uint64_t a[6];
    std::uint32_t flags;
    std::uint32_t pad;
    std::uint64_t ret;
};
static_assert(sizeof(Entry) == k_entry);

struct Target {
    std::uint64_t entity;
    float color[4];
    float glow[4];
    float time;
    int mode;
    float depth_scale;
    float depth_bias;
};
static_assert(sizeof(Target) == 56);

} // namespace cheat::chams::native
