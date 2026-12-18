#include "fx.h"
#include "fx_hlsl.h"
#include "../../chams/native/state.h"
#include "../../chams/native/stub.h"
#include "../../chams/native/vtable.h"
#include "../../../memory/process_reader.h"
#include "../../../offsets/offsets.h"
#include "../../../aim/tracer/tracer.h"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")

// How the pass runs, in short.
// The sky hook of the game's context calls two interpreter stubs, one at the start of a sky group and one at the
// first call after it. The pre list (every frame) keeps the scene target views and copies the depth buffer, the post
// list copies the scene color (the sky is in it by now), draws a fullscreen triangle with ps_fx into the scene
// target and puts the whole pipeline state back. Guards in the lists skip a frame when the targets are not the ones
// that were probed, nothing taken is left open (see interp.asm, k_guard).

namespace cheat::world::fx {
namespace {

namespace cn = cheat::chams::native;
namespace O = ::Offsets;
using Clock = std::chrono::steady_clock;

Config g_cfg;

constexpr std::size_t k_page = 0x7000;
constexpr std::size_t k_image_len = 0x310;

// state page layout
constexpr std::size_t o_ver = 0x00;
constexpr std::size_t o_vs = 0x08;
constexpr std::size_t o_ps = 0x10;
constexpr std::size_t o_cb = 0x18;
constexpr std::size_t o_blend = 0x20;
constexpr std::size_t o_dss = 0x28;
constexpr std::size_t o_rs = 0x30;
constexpr std::size_t o_copy_c = 0x38;
constexpr std::size_t o_copy_d = 0x40;
constexpr std::size_t o_srv_c = 0x48;
constexpr std::size_t o_srv_d = 0x50;
constexpr std::size_t o_res_c = 0x58;
constexpr std::size_t o_res_d = 0x60;
constexpr std::size_t o_rtv = 0x68;
constexpr std::size_t o_dsv = 0xA8;
constexpr std::size_t o_nvp = 0xB0;
constexpr std::size_t o_vp0 = 0xB8;
constexpr std::size_t o_armed = 0xD0;
constexpr std::size_t o_ran = 0xD8;
constexpr std::size_t o_s_blend = 0xE0;
constexpr std::size_t o_s_bf = 0xE8;
constexpr std::size_t o_s_mask = 0xF8;
constexpr std::size_t o_s_stencil = 0xFC;
constexpr std::size_t o_s_dss = 0x100;
constexpr std::size_t o_s_rs = 0x108;
constexpr std::size_t o_s_ps = 0x110;
constexpr std::size_t o_s_vs = 0x118;
constexpr std::size_t o_s_il = 0x120;
constexpr std::size_t o_s_topo = 0x128;
constexpr std::size_t o_s_nvp = 0x12C;
constexpr std::size_t o_s_srv = 0x130;
constexpr std::size_t o_s_vp = 0x140;
constexpr std::size_t o_s_rtv = 0x160;
constexpr std::size_t o_s_dsv = 0x1A0;
constexpr std::size_t o_exp_c = 0x1A8;
constexpr std::size_t o_exp_d = 0x1B0;
constexpr std::size_t o_exp_wh = 0x1B8;
constexpr std::size_t o_seen_c = 0x1C0;
constexpr std::size_t o_seen_d = 0x1C8;
constexpr std::size_t o_desc_c = 0x1D0;
constexpr std::size_t o_desc_d = 0x200;
constexpr std::size_t o_cb_desc = 0x240;
constexpr std::size_t o_blend_desc = 0x260;
constexpr std::size_t o_dss_desc = 0x370;
constexpr std::size_t o_rs_desc = 0x3B0;
constexpr std::size_t o_list_ptr = 0x400;
constexpr std::size_t o_list_ptr2 = 0x408;
constexpr std::size_t o_tex_c = 0x410;
constexpr std::size_t o_tex_d = 0x440;
constexpr std::size_t o_srv_desc_c = 0x470;
constexpr std::size_t o_srv_desc_d = 0x490;
// each list owns the bytes up to the next one: 16 + 72 per entry, upload_list refuses a list that does not fit
constexpr std::size_t o_list_create = 0x600;
constexpr std::size_t o_list_free = 0xE00;
constexpr std::size_t o_list_probe = 0x1E00;
constexpr std::size_t o_list_pre = 0x2E00;
constexpr std::size_t o_list_post = 0x3E00;
constexpr std::size_t o_image = 0x5E00;
static_assert(o_image + k_image_len <= k_page, "state page too small");

constexpr std::uint32_t k_version = 0x31584658;
constexpr std::uint32_t k_vt_release = 0x10;
constexpr std::uint32_t k_vt_get_resource = 0x38;
constexpr std::uint32_t k_vt_get_desc = 0x50;
constexpr int k_slot_copy_resource = 47;
constexpr std::uint64_t k_slot_srv = 26;

enum class Stage { off, create, probe, copies, ready, freeing };

struct Impl {
    Stage stage = Stage::off;
    std::uintptr_t page = 0;
    std::uintptr_t cave = 0;
    std::uint64_t pre_fn = 0;
    std::uint64_t post_fn = 0;
    std::uintptr_t sky_state = 0;
    std::uintptr_t vs_dxbc = 0;
    std::uintptr_t ps_dxbc[2]{};
    bool ms = false;
    std::uint64_t base = 0;
    std::uint64_t ctx = 0;
    std::uint64_t dev = 0;
    std::uint64_t ve = 0;
    std::uint64_t exp_c = 0;
    std::uint64_t exp_d = 0;
    D3D11_TEXTURE2D_DESC dc{};
    D3D11_TEXTURE2D_DESC dd{};
    float vpw = 0.f;
    float vph = 0.f;
    Clock::time_point since{};
    Clock::time_point retry{};
    Clock::time_point t_rate{};
    std::uint32_t rate_pre = 0;
    std::uint32_t rate_post = 0;
    float rate_fps = 0.f;
    int bad = 0;
    bool free_started = false;
    // both lists are armed, an idle pass (nothing to draw) leaves them off and costs nothing
    bool lit = true;
    const char* why = "off";
};

Impl g;
std::vector<std::uint8_t> g_vs_code;
std::vector<std::uint8_t> g_ps_code[2];
std::string g_info;

bool ok_addr(std::uint64_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

std::uint64_t vt_fn(memory::ProcessReader& io, std::uint64_t obj, std::uintptr_t slot) {
    std::uint64_t vt = 0;
    std::uint64_t fn = 0;
    if (!io.read(obj, vt) || !ok_addr(vt)) return 0;
    if (!io.read(vt + slot * 8, fn) || !ok_addr(fn)) return 0;
    return fn;
}

// a system dll function of the game process: same module, same offset
std::uint64_t remote_fn(memory::ProcessReader& io, const char* mod, const char* name) {
    HMODULE h = GetModuleHandleA(mod);
    FARPROC p = h ? GetProcAddress(h, name) : nullptr;
    if (!p) return 0;
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)p, &owner) || !owner) return 0;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(owner, path, MAX_PATH)) return 0;
    const wchar_t* slash = std::wcsrchr(path, L'\\');
    const std::uintptr_t remote = io.module_base(slash ? slash + 1 : path);
    if (!remote) return 0;
    return remote + ((std::uintptr_t)p - (std::uintptr_t)owner);
}

bool compile(const char* src, std::size_t len, const char* entry, const char* profile, bool ms, std::vector<std::uint8_t>& out) {
    D3D_SHADER_MACRO macros[2] = { { ms ? "FX_MS" : nullptr, ms ? "1" : nullptr }, { nullptr, nullptr } };
    ID3DBlob* code = nullptr;
    ID3DBlob* err = nullptr;
    const HRESULT hr = D3DCompile(src, len, "fx", macros, nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (err) err->Release();
    if (FAILED(hr) || !code) return false;
    const auto* p = static_cast<const std::uint8_t*>(code->GetBufferPointer());
    out.assign(p, p + code->GetBufferSize());
    code->Release();
    return !out.empty();
}

// the copy texture and the view for the scene color
bool color_copy_desc(const D3D11_TEXTURE2D_DESC& src, D3D11_TEXTURE2D_DESC& tex, D3D11_SHADER_RESOURCE_VIEW_DESC& sv, bool& ms) {
    DXGI_FORMAT sf = DXGI_FORMAT_UNKNOWN;
    switch (src.Format) {
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R16G16B16A16_FLOAT: sf = DXGI_FORMAT_R16G16B16A16_FLOAT; break;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS: case DXGI_FORMAT_R32G32B32A32_FLOAT: sf = DXGI_FORMAT_R32G32B32A32_FLOAT; break;
    case DXGI_FORMAT_R11G11B10_FLOAT: sf = DXGI_FORMAT_R11G11B10_FLOAT; break;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM: sf = DXGI_FORMAT_R10G10B10A2_UNORM; break;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: sf = DXGI_FORMAT_R8G8B8A8_UNORM; break;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: sf = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; break;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: sf = DXGI_FORMAT_B8G8R8A8_UNORM; break;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: sf = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; break;
    default: return false;
    }
    if (!src.Width || !src.Height || src.Width > 16384 || src.Height > 16384) return false;
    if (src.ArraySize != 1 || src.MipLevels != 1 || !src.SampleDesc.Count || src.SampleDesc.Count > 32) return false;
    ms = src.SampleDesc.Count > 1;
    tex = {};
    tex.Width = src.Width;
    tex.Height = src.Height;
    tex.MipLevels = 1;
    tex.ArraySize = 1;
    tex.Format = src.Format;
    tex.SampleDesc = src.SampleDesc;
    tex.Usage = D3D11_USAGE_DEFAULT;
    tex.BindFlags = D3D11_BIND_SHADER_RESOURCE | (ms ? D3D11_BIND_RENDER_TARGET : 0u);
    sv = {};
    sv.Format = sf;
    sv.ViewDimension = ms ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
    if (!ms) sv.Texture2D.MipLevels = 1;
    return true;
}

// the copy texture and the view for the depth buffer
bool depth_copy_desc(const D3D11_TEXTURE2D_DESC& src, D3D11_TEXTURE2D_DESC& tex, D3D11_SHADER_RESOURCE_VIEW_DESC& sv, bool& ms) {
    DXGI_FORMAT tf = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT sf = DXGI_FORMAT_UNKNOWN;
    switch (src.Format) {
    case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: case DXGI_FORMAT_R32_FLOAT:
        tf = DXGI_FORMAT_R32_TYPELESS; sf = DXGI_FORMAT_R32_FLOAT; break;
    case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        tf = DXGI_FORMAT_R24G8_TYPELESS; sf = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; break;
    case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        tf = DXGI_FORMAT_R32G8X24_TYPELESS; sf = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; break;
    case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_D16_UNORM: case DXGI_FORMAT_R16_UNORM:
        tf = DXGI_FORMAT_R16_TYPELESS; sf = DXGI_FORMAT_R16_UNORM; break;
    default: return false;
    }
    if (!src.Width || !src.Height || src.Width > 16384 || src.Height > 16384) return false;
    if (src.ArraySize != 1 || src.MipLevels != 1 || !src.SampleDesc.Count || src.SampleDesc.Count > 32) return false;
    ms = src.SampleDesc.Count > 1;
    tex = {};
    tex.Width = src.Width;
    tex.Height = src.Height;
    tex.MipLevels = 1;
    tex.ArraySize = 1;
    tex.Format = tf;
    tex.SampleDesc = src.SampleDesc;
    tex.Usage = D3D11_USAGE_DEFAULT;
    tex.BindFlags = D3D11_BIND_SHADER_RESOURCE | (ms ? D3D11_BIND_DEPTH_STENCIL : 0u);
    sv = {};
    sv.Format = sf;
    sv.ViewDimension = ms ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
    if (!ms) sv.Texture2D.MipLevels = 1;
    return true;
}

const char* fmt_name(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return "RGBA16F";
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return "RGBA16";
    case DXGI_FORMAT_R11G11B10_FLOAT: return "R11G11B10F";
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_TYPELESS: return "RGB10A2";
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_TYPELESS: return "RGBA8";
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "RGBA8s";
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_TYPELESS: return "BGRA8";
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return "BGRA8s";
    case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: case DXGI_FORMAT_R32_FLOAT: return "D32";
    case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: return "D24S8";
    case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return "D32S8";
    case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_D16_UNORM: return "D16";
    default: return "?";
    }
}

template <typename T>
void put(memory::ProcessReader& io, std::size_t off, const T& v) {
    io.write_bytes(g.page + off, &v, sizeof(v));
}

template <typename T>
T get(memory::ProcessReader& io, std::size_t off) {
    T v{};
    io.read(g.page + off, v);
    return v;
}

std::uint64_t at(std::size_t off) { return (std::uint64_t)g.page + off; }

// interpreter list builder: one entry per call, arguments a0..a5, bit n of flags loads argument n from memory
struct Lb {
    std::vector<cn::Entry> e;

    std::size_t call(std::uint64_t fn, std::initializer_list<std::uint64_t> a, std::uint32_t flags = 0) {
        cn::Entry x{};
        x.fn = fn;
        std::size_t i = 0;
        for (std::uint64_t v : a)
            if (i < 6) x.a[i++] = v;
        x.flags = flags;
        e.push_back(x);
        return e.size() - 1;
    }
    std::size_t vcall(std::uint32_t vt_offset, std::initializer_list<std::uint64_t> a, std::uint32_t flags = 0) {
        return call(vt_offset, a, flags | cn::k_virtual);
    }
    // Release of the object stored in the slot (null is skipped)
    std::size_t release(std::size_t slot_off) {
        return vcall(k_vt_release, { at(slot_off) }, cn::k_arg_load | cn::k_skip_null);
    }
    // Release and clear: a slot that still holds a released pointer is released a second time by the next list that
    // walks it, which takes a reference of the game away (the render target view dies while the engine uses it)
    std::size_t release_clear(std::size_t slot_off) {
        const std::size_t i = release(slot_off);
        poke64(at(slot_off), 0);
        return i;
    }
    std::size_t guard(std::uint64_t addr, std::uint64_t expect, std::uint32_t skip) {
        return call(0, { addr, expect, skip }, cn::k_guard);
    }
    std::size_t poke64(std::uint64_t addr, std::uint64_t v) { return call(0, { addr, v }, cn::k_poke64); }
    // the guard at index i skips everything up to the entry before `to`
    void skip_to(std::size_t guard_index, std::size_t to) { e[guard_index].a[2] = (std::uint64_t)(to - guard_index - 1); }
};

bool upload_list(memory::ProcessReader& io, std::size_t off, std::size_t end, const Lb& b, bool once) {
    if (off + cn::k_list_head + b.e.size() * cn::k_entry > end) return false;
    std::vector<std::uint8_t> buf(cn::k_list_head + b.e.size() * cn::k_entry);
    const std::uint32_t head[4] = { (std::uint32_t)b.e.size(), once ? 1u : 0u, 0u, 0u };
    std::memcpy(buf.data(), head, sizeof(head));
    if (!b.e.empty()) std::memcpy(buf.data() + cn::k_list_head, b.e.data(), b.e.size() * sizeof(cn::Entry));
    return io.write_bytes(g.page + off, buf.data(), buf.size());
}

bool pending(memory::ProcessReader& io, std::size_t ptr_off) { return get<std::uint64_t>(io, ptr_off) != 0; }

void arm_list(memory::ProcessReader& io, std::size_t ptr_off, std::size_t list_off) {
    put<std::uint64_t>(io, ptr_off, at(list_off));
}

struct Fns {
    std::uint64_t rsgetvp, omget, omset, omgetblend, omsetblend, omgetdss, omsetdss, rsget, rsset, psget, psset, vsget, vsset;
    std::uint64_t ilget, ilset, topoget, toposet, srvget, srvset, pscb, update, draw, copy, rssetvp, memcpy_;
    std::uint64_t cvs, cps, cbuf, cblend, cdss, crs, ctex, csrv;
};

// the frame clock of the post list, optional: the shots then move in steps of the host tick
std::uint64_t g_qpc = 0;

bool resolve(const sky::Env& env, Fns& f) {
    memory::ProcessReader& io = *env.io;
    g_qpc = remote_fn(io, "kernel32.dll", "QueryPerformanceCounter");
    namespace C = O::D3D11Context;
    namespace D = O::D3D11Device;
    f.rsgetvp = vt_fn(io, env.ctx, C::RSGetViewports);
    f.rssetvp = vt_fn(io, env.ctx, C::RSSetViewports);
    f.omget = vt_fn(io, env.ctx, C::OMGetRenderTargets);
    f.omset = vt_fn(io, env.ctx, C::OMSetRenderTargets);
    f.omgetblend = vt_fn(io, env.ctx, C::OMGetBlendState);
    f.omsetblend = vt_fn(io, env.ctx, C::OMSetBlendState);
    f.omgetdss = vt_fn(io, env.ctx, C::OMGetDepthStencilState);
    f.omsetdss = vt_fn(io, env.ctx, C::OMSetDepthStencilState);
    f.rsget = vt_fn(io, env.ctx, C::RSGetState);
    f.rsset = vt_fn(io, env.ctx, C::RSSetState);
    f.psget = vt_fn(io, env.ctx, C::PSGetShader);
    f.psset = sky::orig_psset(env);
    f.vsget = vt_fn(io, env.ctx, C::VSGetShader);
    f.vsset = vt_fn(io, env.ctx, C::VSSetShader);
    f.ilget = vt_fn(io, env.ctx, C::IAGetInputLayout);
    f.ilset = vt_fn(io, env.ctx, C::IASetInputLayout);
    f.topoget = vt_fn(io, env.ctx, C::IAGetPrimitiveTopology);
    f.toposet = vt_fn(io, env.ctx, C::IASetPrimitiveTopology);
    f.srvget = vt_fn(io, env.ctx, C::PSGetShaderResources);
    f.srvset = vt_fn(io, env.ctx, C::PSSetShaderResources);
    f.pscb = vt_fn(io, env.ctx, C::PSSetConstantBuffers);
    f.update = vt_fn(io, env.ctx, C::UpdateSubresource);
    f.draw = vt_fn(io, env.ctx, C::Draw);
    f.copy = vt_fn(io, env.ctx, k_slot_copy_resource);
    f.memcpy_ = remote_fn(io, "ntdll.dll", "memcpy");
    f.cvs = vt_fn(io, env.dev, D::CreateVertexShader);
    f.cps = vt_fn(io, env.dev, D::CreatePixelShader);
    f.cbuf = vt_fn(io, env.dev, D::CreateBuffer);
    f.cblend = vt_fn(io, env.dev, D::CreateBlendState);
    f.cdss = vt_fn(io, env.dev, D::CreateDepthStencilState);
    f.crs = vt_fn(io, env.dev, D::CreateRasterizerState);
    f.ctex = vt_fn(io, env.dev, D::CreateTexture2D);
    f.csrv = vt_fn(io, env.dev, D::CreateShaderResourceView);
    const std::uint64_t* p = &f.rsgetvp;
    for (std::size_t i = 0; i < sizeof(Fns) / sizeof(std::uint64_t); ++i)
        if (!p[i]) return false;
    return true;
}

// ---- resource creation lists -------------------------------------------------------------------------------

bool build_create1(const sky::Env& env, const Fns& f) {
    memory::ProcessReader& io = *env.io;
    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = (UINT)k_image_len;
    cbd.Usage = D3D11_USAGE_DEFAULT;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = FALSE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    dd.StencilEnable = FALSE;
    dd.StencilReadMask = 0xFF;
    dd.StencilWriteMask = 0xFF;
    dd.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS };
    dd.BackFace = dd.FrontFace;
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (!io.write_bytes(g.page + o_cb_desc, &cbd, sizeof(cbd)) || !io.write_bytes(g.page + o_blend_desc, &bd, sizeof(bd)) ||
        !io.write_bytes(g.page + o_dss_desc, &dd, sizeof(dd)) || !io.write_bytes(g.page + o_rs_desc, &rd, sizeof(rd)))
        return false;
    Lb b;
    b.call(f.cvs, { (std::uint64_t)env.dev, g.vs_dxbc, g_vs_code.size(), 0, at(o_vs) });
    b.call(f.cbuf, { (std::uint64_t)env.dev, at(o_cb_desc), 0, at(o_cb) });
    b.call(f.cblend, { (std::uint64_t)env.dev, at(o_blend_desc), at(o_blend) });
    b.call(f.cdss, { (std::uint64_t)env.dev, at(o_dss_desc), at(o_dss) });
    b.call(f.crs, { (std::uint64_t)env.dev, at(o_rs_desc), at(o_rs) });
    return upload_list(io, o_list_create, o_list_free, b, true);
}

// what the pass found: the live scene color and depth textures, their descriptions, the viewport
bool build_probe(const sky::Env& env, const Fns& f) {
    memory::ProcessReader& io = *env.io;
    put<std::uint32_t>(io, o_nvp, 1u);
    const std::uint64_t ctx = (std::uint64_t)env.ctx;
    Lb b;
    // a slot that is skipped must not show an old pointer: zero first, read, copy the identity, release and clear
    b.poke64(at(o_res_c), 0);
    b.poke64(at(o_res_d), 0);
    b.poke64(at(o_seen_c), 0);
    b.poke64(at(o_seen_d), 0);
    b.call(f.rsgetvp, { ctx, at(o_nvp), at(o_vp0) });
    b.call(f.omget, { ctx, 8, at(o_rtv), at(o_dsv) });
    b.vcall(k_vt_get_resource, { at(o_rtv), at(o_res_c) }, cn::k_arg_load | cn::k_skip_null);
    b.vcall(k_vt_get_resource, { at(o_dsv), at(o_res_d) }, cn::k_arg_load | cn::k_skip_null);
    b.vcall(k_vt_get_desc, { at(o_res_c), at(o_desc_c) }, cn::k_arg_load | cn::k_skip_null);
    b.vcall(k_vt_get_desc, { at(o_res_d), at(o_desc_d) }, cn::k_arg_load | cn::k_skip_null);
    b.call(f.memcpy_, { at(o_seen_c), at(o_res_c), 8 });
    b.call(f.memcpy_, { at(o_seen_d), at(o_res_d), 8 });
    b.release_clear(o_res_c);
    b.release_clear(o_res_d);
    for (int i = 0; i < 8; ++i) b.release_clear(o_rtv + (std::size_t)i * 8);
    b.release_clear(o_dsv);
    return upload_list(io, o_list_probe, o_list_pre, b, true);
}

bool build_create2(const sky::Env& env, const Fns& f) {
    memory::ProcessReader& io = *env.io;
    D3D11_TEXTURE2D_DESC tc{}, td{};
    D3D11_SHADER_RESOURCE_VIEW_DESC sc{}, sd{};
    bool msc = false, msd = false;
    if (!color_copy_desc(g.dc, tc, sc, msc) || !depth_copy_desc(g.dd, td, sd, msd) || msc != msd) return false;
    g.ms = msc;
    if (!io.write_bytes(g.page + o_tex_c, &tc, sizeof(tc)) || !io.write_bytes(g.page + o_tex_d, &td, sizeof(td)) ||
        !io.write_bytes(g.page + o_srv_desc_c, &sc, sizeof(sc)) || !io.write_bytes(g.page + o_srv_desc_d, &sd, sizeof(sd)))
        return false;
    const std::uint64_t dev = (std::uint64_t)env.dev;
    Lb b;
    b.call(f.cps, { dev, g.ps_dxbc[g.ms ? 1 : 0], g_ps_code[g.ms ? 1 : 0].size(), 0, at(o_ps) });
    b.call(f.ctex, { dev, at(o_tex_c), 0, at(o_copy_c) });
    b.call(f.ctex, { dev, at(o_tex_d), 0, at(o_copy_d) });
    b.call(f.csrv, { dev, at(o_copy_c), at(o_srv_desc_c), at(o_srv_c) }, 2);
    b.call(f.csrv, { dev, at(o_copy_d), at(o_srv_desc_d), at(o_srv_d) }, 2);
    return upload_list(io, o_list_create, o_list_free, b, true);
}

bool build_free(const sky::Env& env) {
    Lb b;
    for (std::size_t o : { o_vs, o_ps, o_cb, o_blend, o_dss, o_rs, o_srv_c, o_srv_d, o_copy_c, o_copy_d }) b.release_clear(o);
    for (int i = 0; i < 8; ++i) b.release_clear(o_rtv + (std::size_t)i * 8);
    b.release_clear(o_dsv);
    b.poke64(at(o_armed), 0);
    return upload_list(*env.io, o_list_free, o_list_probe, b, true);
}

// ---- the per frame lists -----------------------------------------------------------------------------------

// pre: at the start of a sky group. Keeps the scene views (released at the next pre), copies the depth buffer.
bool build_pre(const sky::Env& env, const Fns& f) {
    const std::uint64_t ctx = (std::uint64_t)env.ctx;
    Lb b;
    b.call(f.rsgetvp, { ctx, at(o_nvp), at(o_vp0) });
    const std::size_t g_vp = b.guard(at(o_vp0) + 8, get<std::uint64_t>(*env.io, o_exp_wh), 0);
    for (int i = 0; i < 8; ++i) b.release_clear(o_rtv + (std::size_t)i * 8);
    b.release_clear(o_dsv);
    b.poke64(at(o_res_c), 0);
    b.poke64(at(o_res_d), 0);
    b.call(f.omget, { ctx, 8, at(o_rtv), at(o_dsv) });
    b.vcall(k_vt_get_resource, { at(o_rtv), at(o_res_c) }, cn::k_arg_load | cn::k_skip_null);
    b.vcall(k_vt_get_resource, { at(o_dsv), at(o_res_d) }, cn::k_arg_load | cn::k_skip_null);
    const std::size_t g_c = b.guard(at(o_res_c), g.exp_c, 0);
    const std::size_t g_d = b.guard(at(o_res_d), g.exp_d, 0);
    b.call(f.copy, { ctx, get<std::uint64_t>(*env.io, o_copy_d), at(o_res_d) }, 4);
    b.poke64(at(o_armed), 1);
    const std::size_t clean = b.release_clear(o_res_c);
    b.release_clear(o_res_d);
    b.skip_to(g_vp, b.e.size());
    b.skip_to(g_c, clean);
    b.skip_to(g_d, clean);
    // the viewport guard skips the releases at the end too, nothing is held at that point
    return upload_list(*env.io, o_list_pre, o_list_post, b, false);
}

// post: after the sky. Copies the scene color, draws the pass over it, puts the state back.
bool build_post(const sky::Env& env, const Fns& f) {
    memory::ProcessReader& io = *env.io;
    const std::uint64_t ctx = (std::uint64_t)env.ctx;
    const std::uint64_t vs = get<std::uint64_t>(io, o_vs);
    const std::uint64_t ps = get<std::uint64_t>(io, o_ps);
    const std::uint64_t cb = get<std::uint64_t>(io, o_cb);
    const std::uint64_t blend = get<std::uint64_t>(io, o_blend);
    const std::uint64_t dss = get<std::uint64_t>(io, o_dss);
    const std::uint64_t rs = get<std::uint64_t>(io, o_rs);
    const std::uint64_t copy_c = get<std::uint64_t>(io, o_copy_c);
    if (!vs || !ps || !cb || !blend || !dss || !rs || !copy_c || !g.ve) return false;
    Lb b;
    const std::size_t g_armed = b.guard(at(o_armed), 1, 0);
    b.poke64(at(o_armed), 0);
    b.poke64(at(o_res_c), 0);
    b.vcall(k_vt_get_resource, { at(o_rtv), at(o_res_c) }, cn::k_arg_load | cn::k_skip_null);
    const std::size_t g_c = b.guard(at(o_res_c), g.exp_c, 0);
    // body: from here to the release of the scene resource
    const std::size_t body = b.call(f.copy, { ctx, copy_c, at(o_res_c) }, 4);
    // save
    b.call(f.omget, { ctx, 8, at(o_s_rtv), at(o_s_dsv) });
    b.call(f.omgetblend, { ctx, at(o_s_blend), at(o_s_bf), at(o_s_mask) });
    b.call(f.omgetdss, { ctx, at(o_s_dss), at(o_s_stencil) });
    b.call(f.rsget, { ctx, at(o_s_rs) });
    b.call(f.psget, { ctx, at(o_s_ps), 0, 0 });
    b.call(f.vsget, { ctx, at(o_s_vs), 0, 0 });
    b.call(f.ilget, { ctx, at(o_s_il) });
    b.call(f.topoget, { ctx, at(o_s_topo) });
    b.call(f.srvget, { ctx, k_slot_srv, 2, at(o_s_srv) });
    put<std::uint32_t>(io, o_s_nvp, 1u);
    b.call(f.rsgetvp, { ctx, at(o_s_nvp), at(o_s_vp) });
    // the settings image: live view projection rows, the viewport of the scene
    b.call(f.memcpy_, { at(o_image), g.ve + O::VisualEngine::ViewMatrix, 64 });
    b.call(f.memcpy_, { at(o_image) + 64, at(o_vp0), 24 });
    if (g_qpc) b.call(g_qpc, { at(o_image) + 88 });
    b.call(f.update, { ctx, cb, 0, 0, at(o_image), 0 });
    // draw
    b.call(f.omset, { ctx, 1, at(o_rtv), 0 });
    b.call(f.omsetblend, { ctx, blend, 0, 0xFFFFFFFFull });
    b.call(f.omsetdss, { ctx, dss, 0 });
    b.call(f.rsset, { ctx, rs });
    b.call(f.rssetvp, { ctx, 1, at(o_vp0) });
    b.call(f.ilset, { ctx, 0 });
    b.call(f.toposet, { ctx, (std::uint64_t)D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST });
    b.call(f.vsset, { ctx, vs, 0, 0 });
    b.call(f.psset, { ctx, ps, 0, 0 });
    b.call(f.pscb, { ctx, 13, 1, at(o_cb) });
    b.call(f.srvset, { ctx, k_slot_srv, 2, at(o_srv_c) });
    b.call(f.draw, { ctx, 3, 0 });
    // restore
    b.call(f.omset, { ctx, 8, at(o_s_rtv), at(o_s_dsv) }, 8);
    b.call(f.omsetblend, { ctx, at(o_s_blend), at(o_s_bf), at(o_s_mask) }, 2 | 8);
    b.call(f.omsetdss, { ctx, at(o_s_dss), at(o_s_stencil) }, 2 | 4);
    b.call(f.rsset, { ctx, at(o_s_rs) }, 2);
    b.call(f.rssetvp, { ctx, at(o_s_nvp), at(o_s_vp) }, 2);
    b.call(f.psset, { ctx, at(o_s_ps), 0, 0 }, 2);
    b.call(f.vsset, { ctx, at(o_s_vs), 0, 0 }, 2);
    b.call(f.ilset, { ctx, at(o_s_il) }, 2);
    b.call(f.toposet, { ctx, at(o_s_topo) }, 2);
    b.call(f.srvset, { ctx, k_slot_srv, 2, at(o_s_srv) });
    for (std::size_t o : { o_s_blend, o_s_dss, o_s_rs, o_s_ps, o_s_vs, o_s_il, o_s_srv, o_s_srv + 8 }) b.release_clear(o);
    for (int i = 0; i < 8; ++i) b.release_clear(o_s_rtv + (std::size_t)i * 8);
    b.release_clear(o_s_dsv);
    b.poke64(at(o_ran), 1);
    const std::size_t clean = b.release_clear(o_res_c);
    b.skip_to(g_armed, b.e.size());
    b.skip_to(g_c, clean);
    (void)body;
    return upload_list(io, o_list_post, o_image, b, false);
}

// ---- settings image ----------------------------------------------------------------------------------------

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

void write_image(const sky::Env& env, const Config& c, const float (&sun)[3]) {
    float f[196]{};
    int fl = 0;
    if (c.on) {
        if (c.grade) fl |= 1;
        if (c.fog) fl |= 2;
        if (c.wet) fl |= 4;
        if (c.lens) fl |= 8;
        if (c.streaks) fl |= 16;
        if (c.snow) fl |= 32;
        if (c.atmo) fl |= 64;
    }
    tracer::Frame tr{};
    if (tracer::collect(tr)) fl |= 128;
    float sx = sun[0], sy = sun[1], sz = sun[2];
    const float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (sl > 1e-4f) { sx /= sl; sy /= sl; sz /= sl; } else { sx = 0.4f; sy = 0.8f; sz = 0.4f; }
    const float day = clampf((sy + 0.05f) / 0.30f, 0.f, 1.f);
    f[24] = (float)(GetTickCount64() % 3600000ull) * 0.001f;
    f[25] = (float)fl;
    f[26] = day;
    f[28] = sx; f[29] = sy; f[30] = sz; f[31] = day;
    f[32] = c.fog_col[0]; f[33] = c.fog_col[1]; f[34] = c.fog_col[2]; f[35] = clampf(c.fog_density, 0.f, 40.f);
    f[36] = c.fog_base; f[37] = clampf(c.fog_falloff, 0.f, 1.f); f[38] = clampf(c.fog_sun, 0.f, 4.f); f[39] = clampf(c.sky_haze, 0.f, 1.f);
    f[40] = c.atmo_zenith[0]; f[41] = c.atmo_zenith[1]; f[42] = c.atmo_zenith[2]; f[43] = clampf(c.atmo_amount, 0.f, 1.f) * 2.f;
    f[44] = clampf(c.exposure, -4.f, 4.f); f[45] = clampf(c.contrast, 0.f, 3.f); f[46] = clampf(c.saturation, 0.f, 3.f); f[47] = clampf(c.vignette, 0.f, 2.f);
    f[48] = c.tint[0]; f[49] = c.tint[1]; f[50] = c.tint[2]; f[51] = clampf(c.grain, 0.f, 1.f);
    f[52] = c.shadow_col[0]; f[53] = c.shadow_col[1]; f[54] = c.shadow_col[2]; f[55] = clampf(c.shadow_amt, 0.f, 1.f);
    f[56] = c.high_col[0]; f[57] = c.high_col[1]; f[58] = c.high_col[2]; f[59] = clampf(c.high_amt, 0.f, 1.f);
    f[60] = clampf(c.wetness, 0.f, 1.f); f[61] = clampf(c.puddles, 0.f, 1.f); f[62] = clampf(c.reflect, 0.f, 1.f); f[63] = clampf(c.sharpness, 0.f, 1.f);
    f[64] = clampf(c.ripples, 0.f, 2.f); f[65] = clampf(c.fresnel, 0.f, 1.f); f[66] = c.floor_only ? 1.f : 0.f; f[67] = clampf(c.reflect_dist, 10.f, 400.f);
    f[68] = clampf(c.lens_amount, 0.f, 1.f); f[69] = clampf(c.lens_size, 0.3f, 3.f); f[70] = clampf(c.streak_amount, 0.f, 1.f); f[71] = clampf(c.streak_len, 0.3f, 3.f);
    f[72] = clampf(c.snow_amount, 0.f, 1.f); f[73] = clampf(c.snow_size, 0.3f, 3.f); f[74] = clampf(c.wind, -2.f, 2.f); f[75] = clampf(c.streak_bright, 0.f, 3.f);
    f[76] = c.streak_col[0]; f[77] = c.streak_col[1]; f[78] = c.streak_col[2];
    f[79] = c.quality <= 0 ? 24.f : c.quality == 1 ? 48.f : 96.f;
    if (fl & 128) {
        std::memcpy(&f[80], tr.head, sizeof(tr.head));
        std::memcpy(&f[100], tr.shots, sizeof(tr.shots));
    }
    // the first 96 bytes (view projection, viewport) belong to the post list
    env.io->write_bytes(g.page + o_image + 96, &f[24], sizeof(f) - 96);
}

// ---- state machine -----------------------------------------------------------------------------------------

void fail(const char* why) {
    g.why = why;
    g.retry = Clock::now() + std::chrono::seconds(4);
    g.stage = Stage::off;
}

bool ensure_page(const sky::Env& env) {
    memory::ProcessReader& io = *env.io;
    if (g.page) return true;
    g.page = (std::uintptr_t)VirtualAllocEx(io.handle(), nullptr, k_page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g.page) return false;
    put<std::uint32_t>(io, o_ver, k_version);
    return true;
}

bool ensure_code(const sky::Env& env) {
    memory::ProcessReader& io = *env.io;
    if (g_vs_code.empty() && !compile(k_vs_hlsl, sizeof(k_vs_hlsl) - 1, "vs_main", "vs_5_0", false, g_vs_code)) return false;
    if (g_ps_code[0].empty() && !compile(k_ps_hlsl, sizeof(k_ps_hlsl) - 1, "ps_fx", "ps_5_0", false, g_ps_code[0])) return false;
    if (g_ps_code[1].empty() && !compile(k_ps_hlsl, sizeof(k_ps_hlsl) - 1, "ps_fx", "ps_5_0", true, g_ps_code[1])) return false;
    const auto alloc = [&](const std::vector<std::uint8_t>& code, std::uintptr_t& at_) {
        if (at_) return true;
        at_ = (std::uintptr_t)VirtualAllocEx(io.handle(), nullptr, code.size() + 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        return at_ && io.write_bytes(at_, code.data(), code.size());
    };
    return alloc(g_vs_code, g.vs_dxbc) && alloc(g_ps_code[0], g.ps_dxbc[0]) && alloc(g_ps_code[1], g.ps_dxbc[1]);
}

bool ensure_stubs(const sky::Env& env) {
    memory::ProcessReader& io = *env.io;
    if (g.cave) return true;
    auto a = cn::interp_stub(g.page);
    auto b = cn::interp_stub(g.page + 8);
    if (a.empty() || b.empty()) return false;
    const auto align16 = [](std::size_t n) { return (n + 15u) & ~std::size_t(15); };
    const std::size_t na = align16(a.size());
    const std::size_t nb = align16(b.size());
    const std::uintptr_t cave = cn::find_cave(io, na + nb);
    if (!cave) return false;
    if (!cn::write_exec(io, cave, a.data(), a.size()) || !cn::write_exec(io, cave + na, b.data(), b.size())) return false;
    FlushInstructionCache(io.handle(), (void*)cave, na + nb);
    g.cave = cave;
    g.pre_fn = cave;
    g.post_fn = cave + na;
    return true;
}

void publish(const sky::Env& env) {
    if (g.sky_state != sky::state_page()) {
        sky::set_fx(env, g.pre_fn, g.post_fn);
        g.sky_state = sky::state_page();
    }
}

void unpublish(const sky::Env& env) {
    if (g.sky_state && g.sky_state == sky::state_page()) sky::set_fx(env, 0, 0);
    g.sky_state = 0;
}

// puts everything back: both lists off, the free list releases what the pass created and holds
void begin_free(const sky::Env& env) {
    memory::ProcessReader& io = *env.io;
    put<std::uint64_t>(io, o_list_ptr2, 0);
    if (!build_free(env)) {
        g.stage = Stage::off;
        return;
    }
    arm_list(io, o_list_ptr, o_list_free);
    g.stage = Stage::freeing;
    g.since = Clock::now();
    g.free_started = true;
}

void clear_slots(const sky::Env& env) {
    static const std::uint8_t zero[0x200]{};
    env.io->write_bytes(g.page + o_vs, zero, 0x1A8 - o_vs);
    env.io->write_bytes(g.page + o_armed, zero, 16);
}

void step_freeing(const sky::Env& env, bool keep_hook) {
    if (!pending(*env.io, o_list_ptr) || Clock::now() - g.since > std::chrono::seconds(2)) {
        put<std::uint64_t>(*env.io, o_list_ptr, 0);
        clear_slots(env);
        g.stage = Stage::off;
        g.why = "off";
        if (!keep_hook) unpublish(env);
    }
}

void count_rate(const sky::Env& env) {
    const auto now = Clock::now();
    if (now - g.t_rate < std::chrono::seconds(1)) return;
    const std::uint32_t pre = sky::fx_runs(env);
    const std::uint32_t post = sky::fx_runs2(env);
    const float dt = std::chrono::duration<float>(now - g.t_rate).count();
    if (g.t_rate.time_since_epoch().count() != 0) g.rate_fps = (float)(post - g.rate_post) / dt;
    g.rate_pre = pre;
    g.rate_post = post;
    g.t_rate = now;
}

} // namespace

Config& cfg() { return g_cfg; }

namespace {

bool effects_on() {
    const Config& c = g_cfg;
    return c.on && (c.grade || c.fog || c.wet || c.lens || c.streaks || c.snow || c.atmo);
}

} // namespace

bool wanted() {
    return effects_on() || tracer::enabled();
}

bool active() { return g.stage != Stage::off; }

void tick(const sky::Env& env, bool want, const float (&sun)[3]) {
    if (!env.io || !env.base || !env.dev || !env.ctx) want = false;
    if (g.page && (g.base != env.base || g.ctx != env.ctx || g.dev != env.dev)) {
        const bool had = g.stage != Stage::off;
        g = Impl{};
        if (had) g.why = "game changed";
    }
    if (!want) {
        if (g.stage == Stage::freeing) {
            step_freeing(env, false);
        } else if (g.stage != Stage::off) {
            if (sky::anchor_ready()) begin_free(env);
            else {
                g.stage = Stage::off;
                g.why = "off";
            }
        } else {
            g.why = "off";
            if (g.sky_state) unpublish(env);
        }
        return;
    }
    if (g.stage == Stage::freeing) {
        step_freeing(env, true);
        return;
    }
    if (!sky::anchor_ready()) {
        g.why = "waiting for the sky hook";
        return;
    }
    if (g.stage == Stage::off && Clock::now() < g.retry) return;
    memory::ProcessReader& io = *env.io;
    if (!ensure_page(env)) { fail("alloc"); return; }
    if (!ensure_code(env)) { fail("fx shader"); return; }
    if (!ensure_stubs(env)) { fail("cave"); return; }
    g.base = env.base;
    g.ctx = env.ctx;
    g.dev = env.dev;
    publish(env);

    std::uint64_t ve = 0;
    io.read(env.base + O::VisualEngine::Pointer, ve);
    if (!ok_addr(ve)) { g.why = "no visual engine"; return; }

    Fns f{};
    switch (g.stage) {
    case Stage::off: {
        if (!resolve(env, f)) { fail("gpu meta"); return; }
        put<std::uint64_t>(io, o_list_ptr, 0);
        put<std::uint64_t>(io, o_list_ptr2, 0);
        if (!build_create1(env, f)) { fail("create list"); return; }
        arm_list(io, o_list_ptr, o_list_create);
        g.stage = Stage::create;
        g.since = Clock::now();
        g.why = "create";
        return;
    }
    case Stage::create: {
        if (pending(io, o_list_ptr)) {
            if (Clock::now() - g.since > std::chrono::seconds(8)) fail("create timeout");
            return;
        }
        if (!get<std::uint64_t>(io, o_vs) || !get<std::uint64_t>(io, o_cb) || !get<std::uint64_t>(io, o_blend) ||
            !get<std::uint64_t>(io, o_dss) || !get<std::uint64_t>(io, o_rs)) {
            fail("create failed");
            return;
        }
        if (!resolve(env, f)) { fail("gpu meta"); return; }
        if (!build_probe(env, f)) { fail("probe list"); return; }
        arm_list(io, o_list_ptr, o_list_probe);
        g.stage = Stage::probe;
        g.since = Clock::now();
        g.bad = 0;
        g.why = "probe";
        return;
    }
    case Stage::probe: {
        if (pending(io, o_list_ptr)) {
            if (Clock::now() - g.since > std::chrono::seconds(3)) g.why = "waiting for a frame";
            return;
        }
        D3D11_TEXTURE2D_DESC dc{}, dd{};
        io.read(g.page + o_desc_c, dc);
        io.read(g.page + o_desc_d, dd);
        const std::uint64_t seen_c = get<std::uint64_t>(io, o_seen_c);
        const std::uint64_t seen_d = get<std::uint64_t>(io, o_seen_d);
        float vp[6]{};
        io.read_bytes(g.page + o_vp0, vp, sizeof(vp));
        // the main view has a color target and a depth buffer, a viewport of its own size and a wide shape
        // (shadow maps, probes and cube faces are square or small): anything else is probed again
        const bool main_view = seen_c && seen_d && dc.Width >= 320 && dc.Height >= 200 && vp[2] >= 320.f && vp[3] >= 200.f &&
                               vp[2] > vp[3] * 1.15f && vp[2] <= (float)dc.Width + 1.f && vp[3] <= (float)dc.Height + 1.f;
        if (!main_view) {
            if (++g.bad > 120) { fail("no main view"); return; }
            if (!resolve(env, f) || !build_probe(env, f)) { fail("probe list"); return; }
            arm_list(io, o_list_ptr, o_list_probe);
            g.since = Clock::now();
            return;
        }
        D3D11_TEXTURE2D_DESC tc{}, td{};
        D3D11_SHADER_RESOURCE_VIEW_DESC sc{}, sd{};
        bool msc = false, msd = false;
        if (!color_copy_desc(dc, tc, sc, msc)) { fail("scene format"); return; }
        if (!depth_copy_desc(dd, td, sd, msd)) { fail("depth format"); return; }
        if (msc != msd) { fail("msaa mismatch"); return; }
        g.dc = dc;
        g.dd = dd;
        g.exp_c = seen_c;
        g.exp_d = seen_d;
        g.vpw = vp[2];
        g.vph = vp[3];
        std::uint32_t wbits = 0, hbits = 0;
        std::memcpy(&wbits, &vp[2], 4);
        std::memcpy(&hbits, &vp[3], 4);
        put<std::uint64_t>(io, o_exp_wh, ((std::uint64_t)hbits << 32) | wbits);
        if (!resolve(env, f) || !build_create2(env, f)) { fail("copy list"); return; }
        arm_list(io, o_list_ptr, o_list_create);
        g.stage = Stage::copies;
        g.since = Clock::now();
        g.why = "copies";
        return;
    }
    case Stage::copies: {
        if (pending(io, o_list_ptr)) {
            if (Clock::now() - g.since > std::chrono::seconds(8)) fail("copy timeout");
            return;
        }
        if (!get<std::uint64_t>(io, o_ps) || !get<std::uint64_t>(io, o_copy_c) || !get<std::uint64_t>(io, o_copy_d) ||
            !get<std::uint64_t>(io, o_srv_c) || !get<std::uint64_t>(io, o_srv_d)) {
            fail("copy failed");
            return;
        }
        g.ve = ve;
        if (!resolve(env, f) || !build_pre(env, f) || !build_post(env, f)) { fail("frame list"); return; }
        write_image(env, g_cfg, sun);
        put<std::uint64_t>(io, o_ran, 0);
        arm_list(io, o_list_ptr, o_list_pre);
        arm_list(io, o_list_ptr2, o_list_post);
        g.lit = true;
        g.stage = Stage::ready;
        g.since = Clock::now();
        g.t_rate = Clock::now();
        g.bad = 0;
        g.why = "on";
        return;
    }
    case Stage::ready: {
        if (g.ve != ve) {
            // the engine object moved (new place): the post list holds its address, rebuild everything from scratch
            g.why = "new place";
            begin_free(env);
            return;
        }
        // the pass runs while an effect is on or a shot is in the air, the rest of the time both lists are off
        const bool run = effects_on() || tracer::alive();
        if (run != g.lit) {
            if (run) {
                put<std::uint64_t>(io, o_ran, 0);
                arm_list(io, o_list_ptr, o_list_pre);
                arm_list(io, o_list_ptr2, o_list_post);
                g.t_rate = Clock::now();
                g.bad = 0;
            } else {
                put<std::uint64_t>(io, o_list_ptr, 0);
                put<std::uint64_t>(io, o_list_ptr2, 0);
            }
            g.lit = run;
        }
        if (!g.lit) {
            g.why = "idle";
            return;
        }
        write_image(env, g_cfg, sun);
        const auto now = Clock::now();
        if (now - g.t_rate >= std::chrono::seconds(1)) {
            const std::uint32_t post_before = g.rate_post;
            count_rate(env);
            const bool frames = g.rate_post != post_before;
            const std::uint64_t ran = get<std::uint64_t>(io, o_ran);
            put<std::uint64_t>(io, o_ran, 0);
            if (!frames) {
                g.why = "on, no sky group";
            } else if (ran) {
                g.bad = 0;
                g.why = "on";
            } else if (++g.bad >= 4) {
                // frames come, the pass never completes: the targets are not the probed ones (resize, new place)
                g.why = "targets changed";
                begin_free(env);
            } else {
                g.why = "on, checking";
            }
        }
        return;
    }
    case Stage::freeing:
        return;
    }
}

void stop(const sky::Env& env) {
    if (!env.io || !env.io->handle() || !g.page) return;
    if (g.stage != Stage::off && g.stage != Stage::freeing && sky::anchor_ready()) begin_free(env);
    const auto t0 = Clock::now();
    while (g.stage == Stage::freeing && Clock::now() - t0 < std::chrono::milliseconds(1500)) {
        Sleep(15);
        step_freeing(env, false);
    }
    unpublish(env);
    g.stage = Stage::off;
    g.why = "off";
}

void forget() {
    g = Impl{};
}

const char* status() { return g.why; }

std::string info() {
    if (g.stage != Stage::ready) return std::string();
    char text[192];
    std::snprintf(text, sizeof(text), "scene %ux%u %s%s, depth %s | %.0f passes/s", g.dc.Width, g.dc.Height, fmt_name(g.dc.Format),
        g.ms ? " msaa" : "", fmt_name(g.dd.Format), g.rate_fps);
    return text;
}

// ---- native weather presets --------------------------------------------------------------------------------

namespace {

struct Preset {
    const char* name;
    int sky;
    void (*fill)(Config&);
};

void set3(float (&d)[3], float r, float g_, float b) {
    d[0] = r;
    d[1] = g_;
    d[2] = b;
}

void p_clear(Config& c) { c = Config{}; }

void p_light_rain(Config& c) {
    c = Config{};
    c.on = true;
    c.wet = true; c.wetness = 0.6f; c.puddles = 0.4f; c.reflect = 0.6f; c.sharpness = 0.5f; c.ripples = 0.8f;
    c.lens = true; c.lens_amount = 0.25f; c.lens_size = 1.1f;
    c.streaks = true; c.streak_amount = 0.35f; c.streak_len = 1.f; c.streak_bright = 0.9f; c.wind = 0.15f;
    c.fog = true; set3(c.fog_col, 0.58f, 0.63f, 0.70f); c.fog_density = 0.30f; c.fog_falloff = 0.01f; c.fog_sun = 0.1f; c.sky_haze = 0.6f;
    c.grade = true; c.exposure = -0.15f; c.contrast = 1.06f; c.saturation = 0.90f; set3(c.tint, 0.96f, 1.f, 1.04f); c.vignette = 0.25f;
}

void p_storm(Config& c) {
    c = Config{};
    c.on = true;
    c.wet = true; c.wetness = 0.95f; c.puddles = 0.8f; c.reflect = 0.9f; c.sharpness = 0.45f; c.ripples = 1.2f; c.reflect_dist = 160.f;
    c.lens = true; c.lens_amount = 0.6f; c.lens_size = 1.f;
    c.streaks = true; c.streak_amount = 0.9f; c.streak_len = 1.3f; c.streak_bright = 1.1f; c.wind = 0.8f;
    c.fog = true; set3(c.fog_col, 0.34f, 0.38f, 0.44f); c.fog_density = 0.9f; c.fog_falloff = 0.012f; c.fog_sun = 0.f; c.sky_haze = 0.9f;
    c.atmo = true; set3(c.atmo_zenith, 0.18f, 0.22f, 0.30f); c.atmo_amount = 0.6f;
    c.grade = true; c.exposure = -0.45f; c.contrast = 1.15f; c.saturation = 0.82f; set3(c.tint, 0.92f, 0.98f, 1.06f);
    set3(c.shadow_col, 0.05f, 0.12f, 0.30f); c.shadow_amt = 0.5f; c.vignette = 0.55f; c.grain = 0.05f;
}

void p_fog(Config& c) {
    c = Config{};
    c.on = true;
    c.fog = true; set3(c.fog_col, 0.74f, 0.77f, 0.81f); c.fog_density = 2.2f; c.fog_falloff = 0.02f; c.fog_sun = 0.3f; c.sky_haze = 1.f;
    c.atmo = true; set3(c.atmo_zenith, 0.50f, 0.58f, 0.72f); c.atmo_amount = 0.7f;
    c.grade = true; c.exposure = -0.1f; c.contrast = 0.96f; c.saturation = 0.9f; c.vignette = 0.2f;
}

void p_snow(Config& c) {
    c = Config{};
    c.on = true;
    c.snow = true; c.snow_amount = 0.8f; c.snow_size = 1.1f; c.wind = 0.35f;
    c.fog = true; set3(c.fog_col, 0.78f, 0.84f, 0.92f); c.fog_density = 0.6f; c.fog_falloff = 0.015f; c.fog_sun = 0.4f; c.sky_haze = 0.8f;
    c.grade = true; c.exposure = 0.15f; c.contrast = 0.96f; c.saturation = 0.85f; set3(c.tint, 0.94f, 0.98f, 1.06f);
    set3(c.high_col, 0.70f, 0.85f, 1.f); c.high_amt = 0.3f;
}

void p_neon(Config& c) {
    c = Config{};
    c.on = true;
    c.wet = true; c.wetness = 1.f; c.puddles = 0.75f; c.reflect = 1.f; c.sharpness = 0.8f; c.fresnel = 0.7f; c.ripples = 1.f; c.reflect_dist = 200.f; c.quality = 2;
    c.lens = true; c.lens_amount = 0.35f;
    c.streaks = true; c.streak_amount = 0.6f; set3(c.streak_col, 0.55f, 0.80f, 1.f); c.streak_bright = 1.4f;
    c.fog = true; set3(c.fog_col, 0.14f, 0.06f, 0.28f); c.fog_density = 0.8f; c.fog_falloff = 0.02f; c.fog_sun = 0.f; c.sky_haze = 0.7f;
    c.grade = true; c.exposure = 0.1f; c.contrast = 1.22f; c.saturation = 1.3f; set3(c.tint, 0.96f, 0.90f, 1.06f);
    set3(c.shadow_col, 0.15f, 0.10f, 0.60f); c.shadow_amt = 0.6f; set3(c.high_col, 1.f, 0.30f, 0.70f); c.high_amt = 0.45f;
    c.vignette = 0.5f; c.grain = 0.04f;
}

void p_dust(Config& c) {
    c = Config{};
    c.on = true;
    c.fog = true; set3(c.fog_col, 0.86f, 0.66f, 0.46f); c.fog_density = 1.f; c.fog_falloff = 0.01f; c.fog_sun = 1.f; c.sky_haze = 0.9f;
    c.atmo = true; set3(c.atmo_zenith, 0.55f, 0.45f, 0.35f); c.atmo_amount = 0.6f;
    c.grade = true; c.exposure = 0.1f; c.contrast = 1.05f; c.saturation = 1.1f; set3(c.tint, 1.f, 0.92f, 0.78f);
    set3(c.high_col, 1.f, 0.60f, 0.25f); c.high_amt = 0.4f; c.vignette = 0.35f; c.grain = 0.03f;
}

void p_mist(Config& c) {
    c = Config{};
    c.on = true;
    c.fog = true; set3(c.fog_col, 0.80f, 0.82f, 0.90f); c.fog_density = 1.3f; c.fog_falloff = 0.045f; c.fog_sun = 0.8f; c.sky_haze = 0.9f;
    c.atmo = true; set3(c.atmo_zenith, 0.55f, 0.65f, 0.85f); c.atmo_amount = 0.55f;
    c.grade = true; c.contrast = 0.98f; c.saturation = 0.95f; set3(c.high_col, 1.f, 0.85f, 0.70f); c.high_amt = 0.25f; c.vignette = 0.15f;
}

const Preset k_presets[] = {
    { "clear", -1, p_clear }, { "light rain", 5, p_light_rain }, { "storm", 0, p_storm }, { "heavy fog", 5, p_fog },
    { "snow", 5, p_snow }, { "neon rain", 2, p_neon }, { "dusty haze", 1, p_dust }, { "dawn mist", 1, p_mist },
};

} // namespace

int preset_count() { return (int)(sizeof(k_presets) / sizeof(k_presets[0])); }

const char* preset_name(int i) { return i >= 0 && i < preset_count() ? k_presets[i].name : ""; }

int preset_sky(int i) { return i >= 0 && i < preset_count() ? k_presets[i].sky : -1; }

void apply_preset(int i) {
    if (i < 0 || i >= preset_count()) return;
    k_presets[i].fill(g_cfg);
}

} // namespace cheat::world::fx
