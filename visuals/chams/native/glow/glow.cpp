#include "glow.h"
#include "glow_hlsl.h"
#include "../state.h"
#include "../../../../memory/process_reader.h"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace cheat::chams::native::glow {
namespace {

constexpr int k_max_entries = 96;
constexpr std::uint32_t L0 = 1, L1 = 2, L2 = 4, L3 = 8;

namespace xc = Offsets::D3D11Context;
namespace xd = Offsets::D3D11Device;

constexpr int c_set_srv = xc::PSSetShaderResources, c_set_ps = xc::PSSetShader, c_set_smp = xc::PSSetSamplers, c_set_vs = xc::VSSetShader, c_draw = xc::Draw, c_set_cb = xc::PSSetConstantBuffers;
constexpr int c_set_il = xc::IASetInputLayout, c_set_gs = xc::GSSetShader, c_set_topo = xc::IASetPrimitiveTopology, c_set_rt = xc::OMSetRenderTargets, c_set_blend = xc::OMSetBlendState, c_set_dss = xc::OMSetDepthStencilState;
constexpr int c_set_rs = xc::RSSetState, c_set_vp = xc::RSSetViewports, c_update = xc::UpdateSubresource, c_clear_rt = xc::ClearRenderTargetView;
constexpr int c_get_srv = xc::PSGetShaderResources, c_get_ps = xc::PSGetShader, c_get_smp = xc::PSGetSamplers, c_get_vs = xc::VSGetShader, c_get_cb = xc::PSGetConstantBuffers, c_get_il = xc::IAGetInputLayout;
constexpr int c_get_topo = xc::IAGetPrimitiveTopology, c_get_rt = xc::OMGetRenderTargets, c_get_blend = xc::OMGetBlendState, c_get_dss = xc::OMGetDepthStencilState, c_get_rs = xc::RSGetState, c_get_vp = xc::RSGetViewports;
constexpr int d_buf = xd::CreateBuffer, d_tex = xd::CreateTexture2D, d_srv = xd::CreateShaderResourceView, d_rtv = xd::CreateRenderTargetView, d_vs = xd::CreateVertexShader, d_ps = xd::CreatePixelShader, d_blend = xd::CreateBlendState, d_dss = xd::CreateDepthStencilState, d_rs = xd::CreateRasterizerState, d_smp = xd::CreateSamplerState;
constexpr int s_getbuffer = Offsets::DxgiSwapChain::GetBuffer;
constexpr int k_topo_trilist = 4;

struct List {
    std::uint32_t count;
    std::uint32_t once;
    std::uint64_t pad;
    Entry e[k_max_entries];
};
static_assert(sizeof(List) == k_list_head + k_max_entries * k_entry);

struct Cb {
    float color[4];
    float texel[2];
    float dir[2];
    float radius;
    float strength;
    float power;
    float radius2;
    float color2[4];
    float strength2;
    float power2;
    float pad0;
    float pad1;
};
static_assert(sizeof(Cb) == 80);

struct Vp {
    float x, y, w, h, zmin, zmax;
};

struct Remote {
    List create;
    List frame;
    std::uint64_t vs_full, ps_mask, ps_blur, ps_comp;
    std::uint64_t tex_mask, rtv_mask, srv_mask;
    std::uint64_t tex_a, rtv_a, srv_a;
    std::uint64_t tex_b, rtv_b, srv_b;
    std::uint64_t smp, cb, blend_add, rs, dss_off;
    std::uint64_t bb, rtv_bb;
    std::uint64_t sv_rtv, sv_dsv, sv_blend, sv_dss, sv_rs, sv_vs, sv_ps, sv_il, sv_smp, sv_cb;
    std::uint64_t sv_srv[2];
    std::uint64_t sv_nvp, sv_sref, sv_smask, sv_topo;
    float sv_bf[4];
    Vp sv_vp;
    float zeros[4];
    Vp vp_full, vp_half;
    std::uint64_t pair[2];
    std::uint64_t nulls[2];
    Cb cb_h, cb_v, cb_c;
    GUID iid;
    D3D11_TEXTURE2D_DESC d_tex_full, d_tex_half;
    D3D11_SAMPLER_DESC d_smp;
    D3D11_BUFFER_DESC d_cb;
    D3D11_BLEND_DESC d_blend;
    D3D11_RASTERIZER_DESC d_rs;
    D3D11_DEPTH_STENCIL_DESC d_dss;
};

struct Blob {
    std::uint64_t addr;
    std::size_t len;
};

enum class Stage { off, creating, ready };

struct Impl {
    Stage stage = Stage::off;
    std::uintptr_t remote = 0;
    std::uintptr_t code = 0;
    std::uint64_t dev = 0, ctx = 0, swap = 0;
    int w = 0, h = 0;
    std::chrono::steady_clock::time_point since{};
    Params last{};
    const char* why = "off";
};

Impl g;
std::vector<unsigned char> g_code[4];

std::uint64_t vt_fn(memory::ProcessReader& io, std::uint64_t obj, int slot) {
    std::uint64_t vt = 0;
    std::uint64_t fn = 0;
    if (!io.read(obj, vt) || !vt) return 0;
    if (!io.read(vt + (std::uint64_t)slot * 8, fn)) return 0;
    return fn;
}

bool compile(const char* entry, const char* profile, std::vector<unsigned char>& out) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    const HRESULT hr = D3DCompile(k_hlsl, sizeof(k_hlsl) - 1, nullptr, nullptr, nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (err) err->Release();
    if (FAILED(hr) || !blob) return false;
    const auto* p = static_cast<const unsigned char*>(blob->GetBufferPointer());
    out.assign(p, p + blob->GetBufferSize());
    blob->Release();
    return !out.empty();
}

bool compile_all() {
    if (!g_code[0].empty()) return true;
    return compile("vs_full", "vs_5_0", g_code[0]) && compile("ps_mask", "ps_5_0", g_code[1]) &&
        compile("ps_blur", "ps_5_0", g_code[2]) && compile("ps_comp", "ps_5_0", g_code[3]);
}

struct Cx {
    memory::ProcessReader* io;
    std::uint64_t dev, ctx, swap;
    std::uintptr_t base;
    List* list;
    int n;
    bool bad;

    std::uint64_t cf(int slot) const { return vt_fn(*io, ctx, slot); }
    std::uint64_t df(int slot) const { return vt_fn(*io, dev, slot); }

    Entry& add(std::uint64_t fn, std::uint32_t flags, std::uint64_t ret = 0) {
        if (n >= k_max_entries) {
            bad = true;
            n = k_max_entries - 1;
        }
        Entry& e = list->e[n++];
        e = {};
        e.fn = fn;
        e.flags = flags;
        e.ret = ret;
        return e;
    }

    void ctx_call(int slot, std::uint64_t a1 = 0, std::uint64_t a2 = 0, std::uint64_t a3 = 0, std::uint64_t a4 = 0, std::uint32_t flags = 0) {
        const std::uint64_t fn = cf(slot);
        if (!fn) bad = true;
        Entry& e = add(fn, flags);
        e.a[0] = ctx; e.a[1] = a1; e.a[2] = a2; e.a[3] = a3; e.a[4] = a4;
    }

    void dev_call(int slot, std::uint64_t a1, std::uint64_t a2, std::uint64_t a3, std::uint64_t a4, std::uint32_t flags) {
        const std::uint64_t fn = df(slot);
        if (!fn) bad = true;
        Entry& e = add(fn, flags);
        e.a[0] = dev; e.a[1] = a1; e.a[2] = a2; e.a[3] = a3; e.a[4] = a4;
    }

    void poke(std::uint64_t at, std::uint64_t v) {
        Entry& e = add(0, k_poke64);
        e.a[0] = at; e.a[1] = v;
    }

    void release(std::uint64_t slot) {
        Entry& e = add(0x10, k_arg_load | k_virtual | k_skip_null);
        e.a[0] = slot;
    }
};

#define AD(field) (c.base + offsetof(Remote, field))

void build_create(Cx& c, const Blob* b) {
    c.list->count = 0;
    c.list->once = 1;
    for (int i = 0; i < 4; ++i) {
        const int slot = i == 0 ? d_vs : d_ps;
        const std::uint64_t out = i == 0 ? AD(vs_full) : i == 1 ? AD(ps_mask) : i == 2 ? AD(ps_blur) : AD(ps_comp);
        c.dev_call(slot, b[i].addr, b[i].len, 0, out, 0);
    }
    struct Tex { std::uint64_t desc, tex, rtv, srv; };
    const Tex tex[3] = {
        { AD(d_tex_full), AD(tex_mask), AD(rtv_mask), AD(srv_mask) },
        { AD(d_tex_half), AD(tex_a), AD(rtv_a), AD(srv_a) },
        { AD(d_tex_half), AD(tex_b), AD(rtv_b), AD(srv_b) },
    };
    for (const Tex& t : tex) {
        c.dev_call(d_tex, t.desc, 0, t.tex, 0, 0);
        c.dev_call(d_rtv, t.tex, 0, t.rtv, 0, L1);
        c.dev_call(d_srv, t.tex, 0, t.srv, 0, L1);
    }
    c.dev_call(d_smp, AD(d_smp), AD(smp), 0, 0, 0);
    c.dev_call(d_buf, AD(d_cb), 0, AD(cb), 0, 0);
    c.dev_call(d_blend, AD(d_blend), AD(blend_add), 0, 0, 0);
    c.dev_call(d_rs, AD(d_rs), AD(rs), 0, 0, 0);
    c.dev_call(d_dss, AD(d_dss), AD(dss_off), 0, 0, 0);
    c.list->count = (std::uint32_t)c.n;
}

void build_frame(Cx& c) {
    c.list->count = 0;
    c.list->once = 0;
    c.poke(AD(bb), 0);
    c.poke(AD(rtv_bb), 0);
    const std::uint64_t gb = vt_fn(*c.io, c.swap, s_getbuffer);
    if (!gb) c.bad = true;
    Entry& e = c.add(gb, 0);
    e.a[0] = c.swap; e.a[1] = 0; e.a[2] = AD(iid); e.a[3] = AD(bb);
    c.dev_call(d_rtv, AD(bb), 0, AD(rtv_bb), 0, L1);
    c.release(AD(bb));
    c.poke(AD(sv_nvp), 1);
    c.ctx_call(c_get_rt, 1, AD(sv_rtv), AD(sv_dsv));
    c.ctx_call(c_get_vp, AD(sv_nvp), AD(sv_vp));
    c.ctx_call(c_get_blend, AD(sv_blend), AD(sv_bf), AD(sv_smask));
    c.ctx_call(c_get_dss, AD(sv_dss), AD(sv_sref));
    c.ctx_call(c_get_rs, AD(sv_rs));
    c.ctx_call(c_get_vs, AD(sv_vs));
    c.ctx_call(c_get_ps, AD(sv_ps));
    c.ctx_call(c_get_il, AD(sv_il));
    c.ctx_call(c_get_topo, AD(sv_topo));
    c.ctx_call(c_get_srv, 0, 2, AD(sv_srv));
    c.ctx_call(c_get_smp, 0, 1, AD(sv_smp));
    c.ctx_call(c_get_cb, 0, 1, AD(sv_cb));

    c.ctx_call(c_set_il, 0);
    c.ctx_call(c_set_topo, k_topo_trilist);
    c.ctx_call(c_set_vs, AD(vs_full), 0, 0, 0, L1);
    c.ctx_call(c_set_gs, 0);
    c.ctx_call(c_set_rs, AD(rs), 0, 0, 0, L1);
    c.ctx_call(c_set_dss, AD(dss_off), 0, 0, 0, L1);
    c.ctx_call(c_set_smp, 0, 1, AD(smp));
    c.ctx_call(c_set_cb, 0, 1, AD(cb));

    c.ctx_call(c_update, AD(cb), 0, 0, AD(cb_h), L1);
    c.ctx_call(c_set_blend, 0, AD(zeros), 0xFFFFFFFFull);
    c.ctx_call(c_set_rt, 1, AD(rtv_a), 0);
    c.ctx_call(c_set_vp, 1, AD(vp_half));
    c.ctx_call(c_set_ps, AD(ps_blur), 0, 0, 0, L1);
    c.ctx_call(c_set_srv, 0, 1, AD(srv_mask));
    c.ctx_call(c_draw, 3, 0);
    c.ctx_call(c_set_srv, 0, 1, AD(nulls));

    c.ctx_call(c_update, AD(cb), 0, 0, AD(cb_v), L1);
    c.ctx_call(c_set_rt, 1, AD(rtv_b), 0);
    c.ctx_call(c_set_srv, 0, 1, AD(srv_a));
    c.ctx_call(c_draw, 3, 0);
    c.ctx_call(c_set_srv, 0, 1, AD(nulls));

    c.ctx_call(c_update, AD(cb), 0, 0, AD(cb_c), L1);
    c.ctx_call(c_set_blend, AD(blend_add), AD(zeros), 0xFFFFFFFFull, 0, L1);
    c.ctx_call(c_set_rt, 1, AD(rtv_bb), 0);
    c.ctx_call(c_set_vp, 1, AD(vp_full));
    c.ctx_call(c_set_ps, AD(ps_comp), 0, 0, 0, L1);
    c.ctx_call(c_set_srv, 0, 2, AD(pair));
    c.ctx_call(c_draw, 3, 0);
    c.ctx_call(c_set_srv, 0, 2, AD(nulls));

    c.ctx_call(c_clear_rt, AD(rtv_mask), AD(zeros), 0, 0, L1);

    c.ctx_call(c_set_rt, 1, AD(sv_rtv), AD(sv_dsv), 0, L3);
    c.ctx_call(c_set_vp, 1, AD(sv_vp));
    c.ctx_call(c_set_blend, AD(sv_blend), AD(sv_bf), AD(sv_smask), 0, L1 | L3);
    c.ctx_call(c_set_dss, AD(sv_dss), AD(sv_sref), 0, 0, L1 | L2);
    c.ctx_call(c_set_rs, AD(sv_rs), 0, 0, 0, L1);
    c.ctx_call(c_set_vs, AD(sv_vs), 0, 0, 0, L1);
    c.ctx_call(c_set_ps, AD(sv_ps), 0, 0, 0, L1);
    c.ctx_call(c_set_il, AD(sv_il), 0, 0, 0, L1);
    c.ctx_call(c_set_topo, AD(sv_topo), 0, 0, 0, L1);
    c.ctx_call(c_set_srv, 0, 2, AD(sv_srv));
    c.ctx_call(c_set_smp, 0, 1, AD(sv_smp));
    c.ctx_call(c_set_cb, 0, 1, AD(sv_cb));
    c.release(AD(sv_rtv));
    c.release(AD(sv_dsv));
    c.release(AD(sv_blend));
    c.release(AD(sv_dss));
    c.release(AD(sv_rs));
    c.release(AD(sv_vs));
    c.release(AD(sv_ps));
    c.release(AD(sv_il));
    c.release(AD(sv_srv));
    c.release(AD(sv_srv) + 8);
    c.release(AD(sv_smp));
    c.release(AD(sv_cb));
    c.release(AD(rtv_bb));
    c.list->count = (std::uint32_t)c.n;
}

void build_free(Cx& c) {
    c.list->count = 0;
    c.list->once = 1;
    const std::uint64_t slots[] = {
        AD(srv_b), AD(rtv_b), AD(tex_b), AD(srv_a), AD(rtv_a), AD(tex_a), AD(srv_mask), AD(rtv_mask), AD(tex_mask),
        AD(smp), AD(cb), AD(blend_add), AD(rs), AD(dss_off), AD(vs_full), AD(ps_mask), AD(ps_blur), AD(ps_comp),
    };
    for (std::uint64_t s : slots) c.release(s);
    c.list->count = (std::uint32_t)c.n;
}

void fill_params(Remote& r, const Env& env, const Params& p) {
    const float w = (float)env.width;
    const float h = (float)env.height;
    const float hw = (float)((env.width + 1) / 2);
    const float hh = (float)((env.height + 1) / 2);
    std::memset(&r.cb_h, 0, sizeof(r.cb_h));
    r.cb_h.texel[0] = 1.f / w; r.cb_h.texel[1] = 1.f / h;
    r.cb_h.dir[0] = 1.f; r.cb_h.dir[1] = 0.f;
    r.cb_h.radius = p.size;
    r.cb_h.radius2 = p.size2;
    r.cb_v = r.cb_h;
    r.cb_v.texel[0] = 1.f / hw; r.cb_v.texel[1] = 1.f / hh;
    r.cb_v.dir[0] = 0.f; r.cb_v.dir[1] = 1.f;
    r.cb_v.radius = p.size * 0.5f;
    r.cb_v.radius2 = p.size2 * 0.5f;
    std::memset(&r.cb_c, 0, sizeof(r.cb_c));
    std::memcpy(r.cb_c.color, p.color, sizeof(r.cb_c.color));
    std::memcpy(r.cb_c.color2, p.color2, sizeof(r.cb_c.color2));
    r.cb_c.strength = p.strength;
    r.cb_c.power = p.power;
    r.cb_c.strength2 = p.strength2;
    r.cb_c.power2 = p.power2;
}

void fill_static(Remote& r, std::uintptr_t base, const Env& env) {
    std::memset(&r, 0, sizeof(r));
    const float w = (float)env.width;
    const float h = (float)env.height;
    const int hw = (env.width + 1) / 2;
    const int hh = (env.height + 1) / 2;
    r.vp_full = { 0.f, 0.f, w, h, 0.f, 1.f };
    r.vp_half = { 0.f, 0.f, (float)hw, (float)hh, 0.f, 1.f };
    r.pair[0] = 0;
    r.iid = __uuidof(ID3D11Texture2D);

    r.d_tex_full.Width = (UINT)env.width;
    r.d_tex_full.Height = (UINT)env.height;
    r.d_tex_full.MipLevels = 1;
    r.d_tex_full.ArraySize = 1;
    r.d_tex_full.Format = DXGI_FORMAT_R8G8_UNORM;
    r.d_tex_full.SampleDesc.Count = 1;
    r.d_tex_full.Usage = D3D11_USAGE_DEFAULT;
    r.d_tex_full.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    r.d_tex_half = r.d_tex_full;
    r.d_tex_half.Width = (UINT)hw;
    r.d_tex_half.Height = (UINT)hh;

    r.d_smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    r.d_smp.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    r.d_smp.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    r.d_smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    r.d_smp.MaxAnisotropy = 1;
    r.d_smp.ComparisonFunc = D3D11_COMPARISON_NEVER;
    r.d_smp.MaxLOD = D3D11_FLOAT32_MAX;

    r.d_cb.ByteWidth = sizeof(Cb);
    r.d_cb.Usage = D3D11_USAGE_DEFAULT;
    r.d_cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

    auto& rt = r.d_blend.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_ONE;
    rt.DestBlend = D3D11_BLEND_ONE;
    rt.BlendOp = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
    rt.DestBlendAlpha = D3D11_BLEND_ONE;
    rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;

    r.d_rs.FillMode = D3D11_FILL_SOLID;
    r.d_rs.CullMode = D3D11_CULL_NONE;
    r.d_rs.DepthClipEnable = TRUE;

    r.d_dss.DepthEnable = FALSE;
    r.d_dss.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    r.d_dss.DepthFunc = D3D11_COMPARISON_ALWAYS;
    (void)base;
}

bool wr(const Env& env, std::uintptr_t at, const void* data, std::size_t n) {
    return env.io->write_bytes(at, data, n);
}

template <typename T>
bool rd(const Env& env, std::uintptr_t at, T& out) {
    return env.io->read(at, out);
}

std::uintptr_t ext_at(const Env& env, std::size_t off) {
    return env.state + k_ext + off;
}

void free_remote(const Env& env) {
    if (g.remote && env.io->handle()) VirtualFreeEx(env.io->handle(), (void*)g.remote, 0, MEM_RELEASE);
    if (g.code && env.io->handle()) VirtualFreeEx(env.io->handle(), (void*)g.code, 0, MEM_RELEASE);
    g.remote = 0;
    g.code = 0;
}

void detach(const Env& env) {
    const std::uint64_t zero = 0;
    wr(env, ext_at(env, offsetof(Ext, list)), &zero, sizeof(zero));
    set_flag(env, k_flag_mask, false);
    set_flag(env, k_flag_mask_dead, false);
    wr(env, ext_at(env, offsetof(Ext, mask_rtv)), &zero, sizeof(zero));
    wr(env, ext_at(env, offsetof(Ext, mask_ps)), &zero, sizeof(zero));
}

void teardown(const Env& env) {
    if (g.stage == Stage::off) return;
    detach(env);
    if (g.remote && g.dev == env.device && g.ctx == env.ctx) {
        Sleep(60);
        Remote* tmp = new Remote();
        Cx c{ env.io, g.dev, g.ctx, g.swap, g.remote, &tmp->frame, 0, false };
        build_free(c);
        if (!c.bad && wr(env, g.remote + offsetof(Remote, frame), c.list, sizeof(List))) {
            const std::uint64_t list = g.remote + offsetof(Remote, frame);
            wr(env, ext_at(env, offsetof(Ext, list)), &list, sizeof(list));
            const auto t0 = std::chrono::steady_clock::now();
            std::uint64_t cur = list;
            while (cur && std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(800)) {
                Sleep(5);
                if (!rd(env, ext_at(env, offsetof(Ext, list)), cur)) break;
            }
            if (cur) detach(env);
            else free_remote(env);
        }
        delete tmp;
    } else {
        free_remote(env);
    }
    g.remote = 0;
    g.code = 0;
    g.stage = Stage::off;
}

bool start(const Env& env) {
    if (!compile_all()) {
        g.why = "glow shaders";
        return false;
    }
    const std::size_t total = g_code[0].size() + g_code[1].size() + g_code[2].size() + g_code[3].size() + 64;
    g.code = (std::uintptr_t)VirtualAllocEx(env.io->handle(), nullptr, total, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g.remote = (std::uintptr_t)VirtualAllocEx(env.io->handle(), nullptr, sizeof(Remote), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g.code || !g.remote) {
        g.why = "glow alloc";
        free_remote(env);
        return false;
    }
    Blob blobs[4]{};
    std::uint64_t at = g.code;
    for (int i = 0; i < 4; ++i) {
        blobs[i] = { at, g_code[i].size() };
        if (!wr(env, (std::uintptr_t)at, g_code[i].data(), g_code[i].size())) {
            g.why = "glow upload";
            free_remote(env);
            return false;
        }
        at += (g_code[i].size() + 15) & ~std::size_t(15);
    }
    Remote* r = new Remote();
    fill_static(*r, g.remote, env);
    fill_params(*r, env, g.last);
    Cx c{ env.io, env.device, env.ctx, env.swap, g.remote, &r->create, 0, false };
    build_create(c, blobs);
    const bool ok = !c.bad && wr(env, g.remote, r, sizeof(Remote));
    delete r;
    if (!ok) {
        g.why = "glow list";
        free_remote(env);
        return false;
    }
    g.dev = env.device; g.ctx = env.ctx; g.swap = env.swap;
    g.w = env.width; g.h = env.height;
    const std::uint64_t list = g.remote + offsetof(Remote, create);
    wr(env, ext_at(env, offsetof(Ext, list)), &list, sizeof(list));
    g.since = std::chrono::steady_clock::now();
    g.stage = Stage::creating;
    g.why = "glow create";
    return true;
}

bool finish(const Env& env) {
    Remote* r = new Remote();
    if (!env.io->read_bytes(g.remote, r, sizeof(Remote))) {
        delete r;
        g.why = "glow read";
        return false;
    }
    const std::uint64_t need[] = {
        r->vs_full, r->ps_mask, r->ps_blur, r->ps_comp, r->tex_mask, r->rtv_mask, r->srv_mask, r->tex_a, r->rtv_a, r->srv_a,
        r->tex_b, r->rtv_b, r->srv_b, r->smp, r->cb, r->blend_add, r->rs, r->dss_off,
    };
    for (std::uint64_t v : need) {
        if (!v) {
            delete r;
            g.why = "glow resources";
            return false;
        }
    }
    r->pair[0] = r->srv_mask;
    r->pair[1] = r->srv_b;
    Cx c{ env.io, env.device, env.ctx, env.swap, g.remote, &r->frame, 0, false };
    build_frame(c);
    const bool ok = !c.bad && wr(env, g.remote + offsetof(Remote, frame), &r->frame, sizeof(List)) &&
        wr(env, g.remote + offsetof(Remote, pair), r->pair, sizeof(r->pair));
    const std::uint64_t mask_rtv = r->rtv_mask;
    const std::uint64_t mask_ps = r->ps_mask;
    delete r;
    if (!ok) {
        g.why = "glow frame";
        return false;
    }
    const std::uint64_t rsget = vt_fn(*env.io, env.ctx, c_get_vp);
    const float wf = (float)env.width;
    const float hf = (float)env.height;
    std::uint32_t wb = 0, hb = 0;
    std::memcpy(&wb, &wf, 4);
    std::memcpy(&hb, &hf, 4);
    wr(env, ext_at(env, offsetof(Ext, mask_w)), &wb, 4);
    wr(env, ext_at(env, offsetof(Ext, mask_h)), &hb, 4);
    wr(env, ext_at(env, offsetof(Ext, mask_rtv)), &mask_rtv, 8);
    wr(env, ext_at(env, offsetof(Ext, mask_ps)), &mask_ps, 8);
    wr(env, ext_at(env, offsetof(Ext, fn_rsget)), &rsget, 8);
    const std::uint64_t list = g.remote + offsetof(Remote, frame);
    wr(env, ext_at(env, offsetof(Ext, list)), &list, 8);
    g.stage = Stage::ready;
    g.why = "on";
    return true;
}

bool same_params(const Params& a, const Params& b) {
    return std::memcmp(&a, &b, sizeof(Params)) == 0;
}

void push_params(const Env& env, const Params& p) {
    Remote tmp{};
    fill_params(tmp, env, p);
    wr(env, g.remote + offsetof(Remote, cb_h), &tmp.cb_h, sizeof(Cb));
    wr(env, g.remote + offsetof(Remote, cb_v), &tmp.cb_v, sizeof(Cb));
    wr(env, g.remote + offsetof(Remote, cb_c), &tmp.cb_c, sizeof(Cb));
}

} // namespace

void set_flag(const Env& env, std::uint32_t bit, bool on) {
    std::uint32_t cur = 0;
    if (!rd(env, ext_at(env, offsetof(Ext, flags)), cur)) return;
    cur = on ? (cur | bit) : (cur & ~bit);
    wr(env, ext_at(env, offsetof(Ext, flags)), &cur, sizeof(cur));
}

void tick(const Env& env, bool want, const Params& p) {
    if (!env.io || !env.state || !env.device || !env.ctx || !env.swap || env.width < 16 || env.height < 16) want = false;
    if (!want) {
        if (g.stage != Stage::off) teardown(env);
        g.why = "off";
        return;
    }
    if (g.stage != Stage::off && (g.dev != env.device || g.ctx != env.ctx || g.swap != env.swap || g.w != env.width || g.h != env.height))
        teardown(env);
    if (g.stage == Stage::off) {
        g.last = p;
        start(env);
        return;
    }
    if (g.stage == Stage::creating) {
        std::uint64_t cur = 1;
        rd(env, ext_at(env, offsetof(Ext, list)), cur);
        if (cur == 0) finish(env);
        else if (std::chrono::steady_clock::now() - g.since > std::chrono::seconds(4)) {
            g.why = "glow timeout";
            teardown(env);
            g.stage = Stage::off;
        }
        return;
    }
    if (!same_params(g.last, p)) {
        g.last = p;
        push_params(env, p);
    }
}

void stop(const Env& env) {
    teardown(env);
    g.why = "off";
}

void forget() {
    g = Impl{};
}

bool ready() {
    return g.stage == Stage::ready;
}

const char* status() {
    return g.why;
}

} // namespace cheat::chams::native::glow
