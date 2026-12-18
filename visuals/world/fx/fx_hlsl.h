#pragma once

namespace cheat::world::fx {

// Fullscreen vertex shader and the effect pixel shader. The pass reads copies of the scene color and depth,
// the live view projection rows of the engine arrive in the first four constants.
// FX_MS builds the multisampled variant (Texture2DMS).
constexpr char k_vs_hlsl[] = R"HLSL(
float4 vs_main(uint id : SV_VertexID) : SV_POSITION
{
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * 2.0 - 1.0, 0.0, 1.0);
}
)HLSL";

constexpr char k_ps_hlsl[] = R"HLSL(
cbuffer FxCB : register(b13)
{
    float4 m0;
    float4 m1;
    float4 m2;
    float4 m3;
    float4 vp;
    float4 vpz;
    float4 g0;
    float4 sun;
    float4 fog0;
    float4 fog1;
    float4 atm;
    float4 gr0;
    float4 gr1;
    float4 gr2;
    float4 gr3;
    float4 wt0;
    float4 wt1;
    float4 rn0;
    float4 rn1;
    float4 rn2;
    float4 tr0;
    float4 tr1;
    float4 tr2;
    float4 tr3;
    float4 tr4;
    float4 trs[24];
};

#ifdef FX_MS
Texture2DMS<float4> scene_t : register(t26);
Texture2DMS<float> depth_t : register(t27);
float4 ld_scene(int2 p) { return scene_t.Load(p, 0); }
float ld_depth(int2 p) { return depth_t.Load(p, 0); }
#else
Texture2D<float4> scene_t : register(t26);
Texture2D<float> depth_t : register(t27);
float4 ld_scene(int2 p) { return scene_t.Load(int3(p, 0)); }
float ld_depth(int2 p) { return depth_t.Load(int3(p, 0)); }
#endif

static const float PI = 3.14159265;

static float3 g_C;
static float g_Bz;
static float g_Aw;
static bool g_rev;
static int2 g_lo;
static int2 g_hi;

float hash21(float2 p)
{
    float3 q = frac(float3(p.x, p.y, p.x) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}

float vnoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float fbm(float2 p)
{
    float s = 0.0;
    float a = 0.5;
    [unroll] for (int i = 0; i < 3; ++i)
    {
        s += a * vnoise(p);
        p = float2(p.x * 1.7 + p.y * 1.3, p.y * 1.7 - p.x * 1.3) + 11.7;
        a *= 0.5;
    }
    return s * 1.14;
}

void init_cam()
{
    float3 n0 = m0.xyz;
    float3 n1 = m1.xyz;
    float3 n3 = m3.xyz;
    float det = dot(n0, cross(n1, n3));
    g_C = -(m0.w * cross(n1, n3) + m1.w * cross(n3, n0) + m3.w * cross(n0, n1)) / (abs(det) > 1e-12 ? det : 1e-12);
    float3 f = normalize(n3);
    g_Aw = dot(m2.xyz, f);
    g_Bz = dot(m2.xyz, g_C) + m2.w;
    g_rev = length(m2.xyz) < 0.5 * length(m3.xyz);
    g_lo = int2(vp.xy);
    g_hi = int2(vp.xy + vp.zw) - 1;
}

bool is_sky(float z)
{
    return g_rev ? (z <= 1e-7) : (z >= 0.9999999);
}

float3 ray_dir(float2 pix)
{
    float2 ndc = float2((pix.x - vp.x) / vp.z * 2.0 - 1.0, 1.0 - (pix.y - vp.y) / vp.w * 2.0);
    float3 d = cross(m0.xyz - ndc.x * m3.xyz, m1.xyz - ndc.y * m3.xyz);
    if (dot(d, m3.xyz) < 0.0)
        d = -d;
    return normalize(d);
}

float3 world_at(int2 p, out bool ok)
{
    p = clamp(p, g_lo, g_hi);
    float z = ld_depth(p);
    ok = !is_sky(z);
    float3 dn = ray_dir(float2(p) + 0.5);
    float den = z * dot(m3.xyz, dn) - dot(m2.xyz, dn);
    float t = g_Bz / (abs(den) > 1e-9 ? den : 1e-9);
    return g_C + dn * t;
}

float3 normal_at(int2 p, float3 P)
{
    bool o1, o2, o3, o4;
    float3 Pr = world_at(p + int2(1, 0), o1);
    float3 Pl = world_at(p - int2(1, 0), o2);
    float3 Pu = world_at(p - int2(0, 1), o3);
    float3 Pd = world_at(p + int2(0, 1), o4);
    float d0 = length(P - g_C);
    float dr = o1 ? length(Pr - g_C) : 1e9;
    float dl = o2 ? length(Pl - g_C) : 1e9;
    float du = o3 ? length(Pu - g_C) : 1e9;
    float dd = o4 ? length(Pd - g_C) : 1e9;
    float3 ex = abs(dr - d0) < abs(d0 - dl) ? Pr - P : P - Pl;
    float3 ey = abs(dd - d0) < abs(d0 - du) ? Pd - P : P - Pu;
    float3 n = cross(ey, ex);
    float nl = length(n);
    n = nl > 1e-12 ? n / nl : float3(0.0, 1.0, 0.0);
    if (dot(n, g_C - P) < 0.0)
        n = -n;
    return n;
}

)HLSL"
R"HLSL(
float4 clip_of(float3 X)
{
    return float4(dot(m0.xyz, X) + m0.w, dot(m1.xyz, X) + m1.w, dot(m2.xyz, X) + m2.w, dot(m3.xyz, X) + m3.w);
}

// how far behind the surface seen at that pixel a point is (view depth, > 0 behind), and the pixel
bool probe(float3 X, out float behind, out int2 px)
{
    behind = -1.0;
    px = int2(0, 0);
    float4 c = clip_of(X);
    if (c.w <= 0.05)
        return false;
    float3 n = c.xyz / c.w;
    if (abs(n.x) >= 1.0 || abs(n.y) >= 1.0)
        return false;
    px = int2((n.x * 0.5 + 0.5) * vp.z + vp.x, (0.5 - 0.5 * n.y) * vp.w + vp.y);
    px = clamp(px, g_lo, g_hi);
    float zs = ld_depth(px);
    if (is_sky(zs))
        return true;
    float ws = g_Bz / (zs - g_Aw);
    behind = c.w - ws;
    return true;
}

float noise2(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }

float3 scene_c5(int2 p, float sharp)
{
    int r = (int)(1.0 + (1.0 - saturate(sharp)) * 3.0 + 0.5);
    float3 c0 = ld_scene(p).rgb;
    float3 a = ld_scene(clamp(p + int2(r, 0), g_lo, g_hi)).rgb;
    float3 b = ld_scene(clamp(p - int2(r, 0), g_lo, g_hi)).rgb;
    float3 c = ld_scene(clamp(p + int2(0, r), g_lo, g_hi)).rgb;
    float3 d = ld_scene(clamp(p - int2(0, r), g_lo, g_hi)).rgb;
    float edge = 8.0 * saturate(sharp);
    float4 w = rcp(1.0 + edge * float4(dot(a - c0, a - c0), dot(b - c0, b - c0), dot(c - c0, c - c0), dot(d - c0, d - c0)));
    return max((2.0 * c0 + a * w.x + b * w.y + c * w.z + d * w.w) / (2.0 + dot(w, float4(1.0, 1.0, 1.0, 1.0))), 0.0);
}

// the color the reflected ray meets (rgb), a = how much to trust it
float4 ssr(float3 P, float3 N, float3 R, float2 spx, float maxd, float steps, float sharp)
{
    float away = dot(normalize(m3.xyz), R);
    float trust = saturate((away - 0.04) * 5.0);
    if (trust <= 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);
    float3 S = P + N * 0.06;
    float3 E = S + R * maxd;
    float4 H0 = clip_of(S);
    float4 H1 = clip_of(E);
    if (H0.w <= 0.05 || H1.w <= 0.05)
        return float4(0.0, 0.0, 0.0, 0.0);
    float k0 = 1.0 / H0.w;
    float k1 = 1.0 / H1.w;
    float2 s0 = H0.xy * k0;
    float2 s1 = H1.xy * k1;
    float2 dd = s1 - s0;
    float tmax = 1.0;
    if (dd.x > 1e-6) tmax = min(tmax, (1.0 - s0.x) / dd.x);
    if (dd.x < -1e-6) tmax = min(tmax, (-1.0 - s0.x) / dd.x);
    if (dd.y > 1e-6) tmax = min(tmax, (1.0 - s0.y) / dd.y);
    if (dd.y < -1e-6) tmax = min(tmax, (-1.0 - s0.y) / dd.y);
    tmax = saturate(tmax);
    float pixels = length(dd * tmax * 0.5 * vp.zw);
    int n = (int)clamp(pixels / 3.0, 8.0, steps);
    float jit = noise2(spx);
    float3 Q0 = S * k0;
    float3 Q1 = E * k1;
    float3 ndc0 = H0.xyz * k0;
    float3 ndc1 = H1.xyz * k1;
    float last_t = 0.0;
    float lastw = H0.w;
    [loop] for (int i = 1; i <= n; ++i)
    {
        float t = tmax * ((float)i - jit) / (float)n;
        float k = lerp(k0, k1, t);
        float w = 1.0 / k;
        float3 nn = lerp(ndc0, ndc1, t);
        if (abs(nn.x) >= 1.0 || abs(nn.y) >= 1.0 || w <= 0.05)
            break;
        int2 px = clamp(int2((nn.x * 0.5 + 0.5) * vp.z + vp.x, (0.5 - 0.5 * nn.y) * vp.w + vp.y), g_lo, g_hi);
        float zs = ld_depth(px);
        if (is_sky(zs))
        {
            last_t = t;
            lastw = w;
            continue;
        }
        float behind = w - g_Bz / (zs - g_Aw);
        float thick = abs(w - lastw) * 1.5 + 0.25;
        if (behind > 0.0 && behind < thick)
        {
            float3 a = lerp(Q0, Q1, last_t) / lerp(k0, k1, last_t);
            float3 b = lerp(Q0, Q1, t) / k;
            float hb = -1.0;
            int2 hp = px;
            [unroll] for (int r = 0; r < 6; ++r)
            {
                float3 m = (a + b) * 0.5;
                float bm;
                int2 pm;
                probe(m, bm, pm);
                if (bm > 0.0) { b = m; hb = bm; hp = pm; } else a = m;
            }
            if (hb <= 0.0) probe(b, hb, hp);
            float conf = saturate(1.0 - max(hb, 0.0) / 0.6);
            float2 e = min(float2(hp - g_lo), float2(g_hi - hp)) / (0.08 * vp.zw);
            float travel = length(b - S);
            float fade = saturate(min(e.x, e.y)) * saturate(1.25 - travel / maxd) * trust * conf;
            return float4(scene_c5(hp, sharp), saturate(fade));
        }
        last_t = t;
        lastw = w;
    }
    return float4(0.0, 0.0, 0.0, 0.0);
}

)HLSL"
R"HLSL(
float3 sky_fallback(float3 R)
{
    float h = saturate(R.y);
    float3 hor = fog0.rgb;
    float3 zen = (atm.r + atm.g + atm.b) > 0.0 ? atm.rgb : fog0.rgb * 0.6;
    float3 c = lerp(hor, zen, pow(h, 0.5));
    c += float3(1.0, 0.8, 0.55) * pow(saturate(dot(R, sun.xyz)), 48.0) * sun.w * 1.5;
    return c * (R.y > -0.05 ? 1.0 : 0.4);
}

float2 ripple_grad(float2 xz, float t)
{
    float2 g = float2(0.0, 0.0);
    [unroll] for (int l = 0; l < 2; ++l)
    {
        float s = 2.1 + (float)l * 1.35;
        float2 uv = xz * s + float2((float)l * 7.13, (float)l * 3.71);
        float2 id = floor(uv);
        float2 f = frac(uv) - 0.5;
        float h = hash21(id + (float)l * 13.0);
        float2 off = (float2(hash21(id + 1.7), hash21(id + 9.3)) - 0.5) * 0.5;
        float ph = frac(t * (0.55 + 0.35 * h) + h * 5.0);
        float2 dv = f - off;
        float r = length(dv);
        float ring = r - ph * 0.46;
        float env = exp(-ring * ring * 320.0) * (1.0 - ph) * (1.0 - ph);
        g += dv / max(r, 1e-3) * env * cos(ring * 55.0);
    }
    return g;
}

// screen drops: each cell holds a drop that grows, stays and fades, bending the image behind it
void lens_drops(float2 pix, float t, out float2 refr, out float hl)
{
    refr = float2(0.0, 0.0);
    hl = 0.0;
    float amount = saturate(rn0.x);
    float size = max(rn0.y, 0.2);
    float2 uv = pix / max(vp.w, 1.0);
    [unroll] for (int l = 0; l < 3; ++l)
    {
        float sc = (6.0 + 5.0 * (float)l) / size;
        float2 q = uv * sc;
        q.y -= t * (0.012 + 0.01 * (float)l) * sc;
        float2 id = floor(q);
        float2 f = frac(q) - 0.5;
        float h1 = hash21(id + (float)l * 17.0);
        float h2 = hash21(id * 1.7 + 3.1);
        float h3 = hash21(id * 0.7 + 9.2);
        float2 c = (float2(h1, h2) - 0.5) * 0.42;
        float life = frac(t * (0.045 + 0.04 * h3) + h1);
        float grow = smoothstep(0.0, 0.18, life) * (1.0 - smoothstep(0.78, 1.0, life));
        float R = (0.17 + 0.13 * h2) * grow;
        float2 dv = f - c;
        float dist = length(dv);
        float present = step(h3, amount);
        float inside = smoothstep(R, R * 0.72, dist) * present;
        refr += -(dv / max(R, 1e-3)) * inside * 0.075 * vp.w;
        float rim = smoothstep(R * 0.55, R, dist) * inside;
        hl += rim * 0.35 + inside * smoothstep(R * 0.45, 0.0, length(dv - float2(-0.04, 0.06) * R * 3.0)) * 0.6;
    }
}

float rain_streaks(float2 pix, float t)
{
    float amount = saturate(rn0.z);
    float len = max(rn0.w, 0.3);
    float wind = rn1.z;
    float2 uv = pix / max(vp.w, 1.0);
    float s = 0.0;
    [unroll] for (int l = 0; l < 3; ++l)
    {
        float sc = 60.0 + (float)l * 38.0;
        float2 q = float2(uv.x * sc + uv.y * sc * wind * 0.35, uv.y * sc * 0.16 / len);
        q.y += t * (7.0 + (float)l * 3.0);
        float2 id = floor(q);
        float2 f = frac(q);
        float h = hash21(id + (float)l * 7.7);
        float on = step(1.0 - amount * 0.42, h);
        float x = smoothstep(0.42, 0.5, f.x) * smoothstep(0.58, 0.5, f.x);
        float y = smoothstep(0.0, 0.25, f.y) * smoothstep(1.0, 0.35, f.y);
        s += on * x * y * (0.6 - 0.14 * (float)l);
    }
    return s;
}

float snow_flakes(float2 pix, float t)
{
    float amount = saturate(rn1.x);
    float size = max(rn1.y, 0.2);
    float wind = rn1.z;
    float2 uv = pix / max(vp.w, 1.0);
    float s = 0.0;
    [unroll] for (int l = 0; l < 4; ++l)
    {
        float sc = (9.0 + 8.0 * (float)l) / size;
        float2 q = uv * sc;
        q.y += t * (0.55 + 0.35 * (float)l) * 0.4;
        q.x += wind * t * 0.12 * (float)(l + 1) * 0.3;
        float2 id = floor(q);
        float2 f = frac(q) - 0.5;
        float h1 = hash21(id + (float)l * 5.3);
        float h2 = hash21(id * 1.3 + 2.7);
        float sway = sin(t * (0.6 + h1) + h2 * 6.28) * 0.18;
        float2 c = float2(sway, 0.0) + (float2(h1, h2) - 0.5) * 0.4;
        float r = 0.045 + 0.06 * h2 + 0.012 * (float)l;
        float on = step(h1, amount * 0.55);
        s += on * smoothstep(r, r * 0.25, length(f - c)) * (0.95 - 0.14 * (float)l);
    }
    return s;
}

)HLSL"
R"HLSL(
// ---- onhit tracers ----------------------------------------------------------------------------------------
// Shots arrive as three rows each: A.xyz and the age, B.xyz and the life, a random seed. A shot is a curved beam from
// the muzzle A to the hit B: the head runs out at the speed in tr3.x, then the tail runs in. Pulses of light run along
// the beam from the muzzle to the hit. Everything is measured on the screen from the live projection and tested
// against the depth of the scene, so the beams sit in the world. The age of a shot is the age the host wrote plus the
// time the frame clock (stamped into vpz.zw by the post list) has run since then, so the motion is smooth at the frame
// rate of the game and not in steps of the host tick.
static float g_ws;
static bool g_ws_ok;

float surface_w(float2 pf)
{
    if (!g_ws_ok)
    {
        float z = ld_depth(clamp(int2(pf), g_lo, g_hi));
        g_ws = is_sky(z) ? 1e9 : g_Bz / (z - g_Aw);
        g_ws_ok = true;
    }
    return g_ws;
}

// pixel position and view depth of a point, false when it is behind the camera
bool point_screen(float3 P, out float2 s, out float w)
{
    float4 c = clip_of(P);
    s = float2(0.0, 0.0);
    w = c.w;
    if (c.w < 0.08)
        return false;
    float2 n = c.xy / c.w;
    s = float2((n.x * 0.5 + 0.5) * vp.z + vp.x, (0.5 - 0.5 * n.y) * vp.w + vp.y);
    return true;
}

// the part of a segment in front of the camera
bool seg_screen(float3 P0, float3 P1, out float2 s0, out float2 s1, out float w0, out float w1)
{
    s0 = float2(0.0, 0.0);
    s1 = float2(0.0, 0.0);
    float4 c0 = clip_of(P0);
    float4 c1 = clip_of(P1);
    w0 = c0.w;
    w1 = c1.w;
    if (c0.w < 0.08 && c1.w < 0.08)
        return false;
    if (c0.w < 0.08)
        c0 = lerp(c0, c1, (0.08 - c0.w) / (c1.w - c0.w));
    else if (c1.w < 0.08)
        c1 = lerp(c1, c0, (0.08 - c1.w) / (c0.w - c1.w));
    float2 n0 = c0.xy / c0.w;
    float2 n1 = c1.xy / c1.w;
    s0 = float2((n0.x * 0.5 + 0.5) * vp.z + vp.x, (0.5 - 0.5 * n0.y) * vp.w + vp.y);
    s1 = float2((n1.x * 0.5 + 0.5) * vp.z + vp.x, (0.5 - 0.5 * n1.y) * vp.w + vp.y);
    w0 = c0.w;
    w1 = c1.w;
    return true;
}

// a round glow with four thin spikes on the diagonals (zero from 8.5 radii on, the callers stop there)
float flare_i(float2 d, float R)
{
    float r2 = dot(d, d) / (R * R);
    float r = sqrt(r2);
    float2 q = float2(d.x + d.y, d.x - d.y) * 0.70711;
    float sp = exp(-abs(q.x) / (R * 0.06)) * exp(-abs(q.y) / (R * 1.8)) + exp(-abs(q.y) / (R * 0.06)) * exp(-abs(q.x) / (R * 1.8));
    float halo = exp(-r * 0.5) * (1.0 - smoothstep(3.0, 8.5, r));
    return exp(-r2 * 2.6) + 0.20 * halo + 0.45 * sp * (1.0 - smoothstep(2.0, 8.0, r));
}

// seconds the frame clock has run since the host wrote the shots; a clock that is not there or a stale write gives 0 or
// a short step
float frame_dt()
{
    uint lo = asuint(vpz.z);
    uint hi = asuint(vpz.w);
    if ((lo | hi) == 0u)
        return 0.0;
    int d = asint(lo - asuint(tr3.w));
    return clamp((float)d * tr3.z, 0.0, 0.12);
}

// one pulse: d is how far behind its head in pulse spacings. It rises softly, fades into a long tail and is zero where
// the next one starts, so no edge crosses the beam
float pulse_at(float d)
{
    return exp(-d * 6.5) * smoothstep(0.0, 0.07, d) * (1.0 - smoothstep(0.90, 1.0, d));
}

// additive color of every shot at this pixel; a = how much there is (the pass keeps the rest of the scene alone)
float4 tracers(float2 pf)
{
    float3 acc = float3(0.0, 0.0, 0.0);
    float cover = 0.0;
    int n = min((int)(tr0.x + 0.5), 8);
    int beams = clamp((int)(tr0.y + 0.5), 1, 6);
    float width = tr0.z;
    float strength = tr0.w;
    float3 ccore = tr1.rgb;
    float fsize = tr1.w;
    float3 cglow = tr2.rgb;
    float curve = tr2.w;
    float speed = max(tr3.x, 50.0);
    float walls = tr3.y;
    float runk = tr4.x;
    float Fpx = 0.5 * vp.w * length(m1.xyz) / max(length(m3.xyz), 1e-6);
    float dt = frame_dt();
    g_ws_ok = false;

    [loop] for (int i = 0; i < n; ++i)
    {
        float4 a4 = trs[i * 3];
        float4 b4 = trs[i * 3 + 1];
        float seed = trs[i * 3 + 2].x;
        float age = a4.w + dt;
        float life = b4.w;
        if (age < 0.0 || age >= life)
            continue;
        float3 A = a4.xyz;
        float3 B = b4.xyz;
        float dist3 = length(B - A);
        float travel = max(dist3 / speed, 0.03);
        float head = saturate(age / travel);
        // after the landing the beam holds, then it fades and the tail runs in over the last part of its life
        float k = saturate((age - travel) / max(life - travel, 0.05));
        float tail = smoothstep(0.40, 1.0, k) * 0.9;
        float alpha = 1.0 - smoothstep(0.30, 1.0, k);
        float3 P0 = lerp(A, B, tail);
        float3 P1 = lerp(A, B, head);
        float sk = (seed - 0.5) * 1.4;

        float2 s0, s1;
        float w0, w1;
        if (seg_screen(P0, P1, s0, s1, w0, w1))
        {
            float2 d = s1 - s0;
            float L = max(length(d), 1.0);
            float2 dir = d / L;
            float2 nrm = float2(-dir.y, dir.x);
            float2 q = pf - s0;
            float along = dot(q, dir);
            float perp = dot(q, nrm);
            float uu = saturate(along / L);
            float wd = 1.0 / lerp(1.0 / w0, 1.0 / w1, uu);
            float ppu = Fpx / wd;
            float hw = clamp(width * 0.5 * ppu, 0.9, 5.0);
            // far away the beam is a thin line: the glow keeps a size of its own so it still reads
            float hg = max(hw, 1.6);
            float bowmax = curve * L * 0.07;
            float pad = bowmax * 2.0 + hg * 12.5;
            if (along > -pad && along < L + pad && abs(perp) < pad)
            {
                // where on the whole shot this pixel is, in studs from the muzzle
                float tw = uu * w0 / max((1.0 - uu) * w1 + uu * w0, 1e-4);
                float pos = lerp(tail, head, tw) * dist3;
                float light = 0.0;
                float halo = 0.0;
                float hot = 0.0;
                [loop] for (int b = 0; b < beams; ++b)
                {
                    float kb = beams > 1 ? ((float)b / (float)(beams - 1)) * 2.0 - 1.0 : 0.0;
                    float hb = hash21(float2(seed * 91.7 + (float)b, (float)b * 3.1 + seed));
                    float amp = (kb + sk + (hb - 0.5) * 0.3) * bowmax;
                    float bow = amp * 4.0 * uu * (1.0 - uu);
                    float slope = amp * 4.0 * (1.0 - 2.0 * uu) / L;
                    float dv = perp - bow;
                    float dd = abs(dv) * rsqrt(1.0 + slope * slope);
                    float over = along - clamp(along, 0.0, L);
                    if (over != 0.0)
                        dd = length(float2(over, dv));
                    float wb = 1.0 - 0.35 * abs(kb);
                    float tw2 = hw * (1.0 - 0.40 * abs(kb));
                    // light running from the muzzle to the hit, every beam with a phase of its own
                    float pulse = runk > 0.001 ? pulse_at(frac((age * 150.0 * runk - pos) / 14.0 + hb + seed)) : 0.3;
                    float rg = 0.42 + 0.95 * pulse;
                    float core = exp(-dd * dd / (tw2 * tw2));
                    float mid = exp(-dd * dd / (9.0 * hg * hg));
                    float outer = max(exp(-dd / (hg * 6.0)) - 0.135, 0.0);
                    light += (core + 0.35 * mid) * wb * rg;
                    halo += (0.55 * mid + outer) * wb * (0.6 + 0.8 * pulse);
                    hot += core * pulse * wb;
                }
                // one beam alone is not the sum of several: it gets the brightness back
                float gain = 1.0 + 0.8 * (1.0 - (float)(beams - 1) / 5.0);
                float env = lerp(0.65, 1.0, uu) * smoothstep(0.0, 0.07, tw) * gain;
                light = min(light, 2.5) * env;
                halo = min(halo, 3.0) * env;
                hot = min(hot, 1.5) * env;
                float vis = 1.0;
                if (light + halo > 0.0006)
                {
                    float behind = wd - surface_w(pf);
                    vis = 1.0 - smoothstep(0.0, 0.4 + wd * 0.01, behind);
                    vis = lerp(vis, 1.0, walls * 0.45);
                }
                float3 bc = ccore * (light + hot * 0.35) + cglow * (light * 0.5 + halo * 0.45) * strength;
                acc += bc * alpha * vis;
                cover = max(cover, (light + halo * 0.35) * alpha * vis);
            }
        }

        // the bright tip, the burst where the shot lands and a short flash at the muzzle
        float2 sh, sb, sm;
        float wh, wb2, wm;
        float3 fcol = lerp(ccore, cglow, 0.25);
        if (point_screen(P1, sh, wh) && head < 1.0)
        {
            float R = clamp(fsize * 0.5 * Fpx / wh, 4.0, 90.0);
            float2 dd = pf - sh;
            if (dot(dd, dd) < R * R * 72.0)
            {
                float fi = flare_i(dd, R) * alpha;
                float vis = 1.0 - smoothstep(0.0, 0.5 + wh * 0.01, wh - surface_w(pf));
                vis = lerp(vis, 1.0, walls * 0.45);
                acc += fcol * fi * vis * strength;
                cover = max(cover, fi * vis);
            }
        }
        float arrived = smoothstep(0.0, 0.06, age - travel);
        if (arrived > 0.0 && point_screen(B, sb, wb2))
        {
            float burst = saturate(1.0 - (age - travel) / max(life * 0.6, 0.1));
            float breathe = 1.0 + 0.12 * sin((age - travel) * 24.0);
            float R = clamp(fsize * (0.8 + 0.5 * (1.0 - burst)) * Fpx / wb2, 5.0, 120.0);
            float2 dd = pf - sb;
            if (dot(dd, dd) < R * R * 72.0)
            {
                float fi = flare_i(dd, R) * burst * burst * arrived * breathe;
                float vis = 1.0 - smoothstep(0.0, 0.5 + wb2 * 0.01, wb2 - surface_w(pf));
                vis = lerp(vis, 1.0, walls * 0.45);
                acc += fcol * fi * vis * strength * 1.4;
                cover = max(cover, fi * vis);
            }
        }
        if (age < 0.12 && point_screen(A, sm, wm))
        {
            float R = clamp(fsize * 0.35 * Fpx / wm, 3.0, 40.0);
            float2 dd = pf - sm;
            if (dot(dd, dd) < R * R * 60.0)
            {
                float fi = exp(-dot(dd, dd) / (R * R) * 2.0) * (1.0 - smoothstep(0.0, 0.12, age));
                acc += fcol * fi * strength;
                cover = max(cover, fi);
            }
        }
    }
    return float4(acc, cover);
})HLSL"
R"HLSL(
float3 grade(float3 c, float2 pix)
{
    c *= exp2(gr0.x);
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = lerp(float3(l, l, l), c, gr0.z);
    c = (c - 0.18) * gr0.y + 0.18;
    c *= gr1.rgb;
    float lm = dot(c, float3(0.2126, 0.7152, 0.0722));
    float sh = 1.0 - smoothstep(0.0, 0.45, lm);
    float hi = smoothstep(0.35, 1.6, lm);
    c = lerp(c, c * (1.0 + gr2.rgb * 2.0), sh * gr2.w);
    c = lerp(c, c * (1.0 + gr3.rgb * 1.2), hi * gr3.w);
    if (gr0.w > 0.0)
    {
        float2 q = (pix - vp.xy) / vp.zw - 0.5;
        float v = saturate(1.0 - dot(q, q) * 2.2 * gr0.w);
        c *= lerp(1.0, v * v * (3.0 - 2.0 * v), 0.85);
    }
    if (gr1.w > 0.0)
        c *= 1.0 + (hash21(pix + g0.x * 60.0) - 0.5) * gr1.w;
    return max(c, 0.0);
}

float4 ps_fx(float4 pos : SV_POSITION) : SV_TARGET
{
    init_cam();
    int fl = (int)(g0.y + 0.5);
    float t = g0.x;
    float2 pf = pos.xy;

    float4 trc = float4(0.0, 0.0, 0.0, 0.0);
    if ((fl & 128) != 0)
        trc = tracers(pf);
    if ((fl & 127) == 0 && trc.a < 0.0006)
        discard;

    float2 refr = float2(0.0, 0.0);
    float drop_hl = 0.0;
    if ((fl & 8) != 0)
        lens_drops(pf, t, refr, drop_hl);
    int2 p = clamp(int2(pf + refr), g_lo, g_hi);

    float4 sc = ld_scene(p);
    float3 col = sc.rgb;
    float z = ld_depth(p);
    bool sky = is_sky(z);
    float3 dn = ray_dir(float2(p) + 0.5);
    float3 P = g_C;
    float dist = 0.0;
    if (!sky)
    {
        bool ok;
        P = world_at(p, ok);
        dist = length(P - g_C);
    }
    float3 sunv = normalize(sun.xyz);

    // wet world: darker surfaces, puddles with rippling mirror reflections
    if ((fl & 4) != 0 && !sky)
    {
        float3 N = normal_at(p, P);
        float flo = smoothstep(0.55, 0.85, N.y);
        float mask = lerp(1.0, flo, saturate(wt1.z));
        if (mask > 0.01)
        {
            float wet = saturate(wt0.x);
            float n = fbm(P.xz * 0.11 + 4.0);
            float cover = saturate(wt0.y);
            float pud = smoothstep(1.0 - cover * 0.95, 1.0 - cover * 0.95 + 0.14, n);
            float gloss = saturate(wet * (0.3 + 0.7 * pud));
            float2 rg = ripple_grad(P.xz, t) * wt1.x * pud * 0.9 * saturate(1.0 - dist / 70.0);
            float3 Nr = normalize(N + float3(rg.x, 0.0, rg.y));
            col *= lerp(1.0, 0.55, wet * mask * (0.5 + 0.5 * pud));
            float3 V = -dn;
            float3 R = reflect(dn, Nr);
            float f0 = lerp(0.04, 0.02, saturate(wt1.y));
            float fres = f0 + (1.0 - f0) * pow(saturate(1.0 - dot(Nr, V)), lerp(2.0, 5.0, saturate(wt1.y)));
            float4 hit = float4(0.0, 0.0, 0.0, 0.0);
            if (wt0.z > 0.001)
                hit = ssr(P, Nr, R, pf, max(wt1.w, 10.0), max(rn2.w, 16.0), wt0.w);
            float3 refl = lerp(sky_fallback(R), hit.rgb, hit.a);
            float amount = saturate(mask * gloss * wt0.z * (0.28 + 0.72 * fres) * 1.9);
            col = lerp(col, refl, amount);
            col += float3(1.0, 0.85, 0.6) * pow(saturate(dot(R, sunv)), 60.0) * sun.w * gloss * mask * 0.6;
        }
    }

    // fog and aerial perspective
    if ((fl & 2) != 0)
    {
        float3 fcol = fog0.rgb;
        float sunk = pow(saturate(dot(dn, sunv)), 6.0) * fog1.z;
        fcol += float3(1.0, 0.78, 0.5) * sunk * sun.w;
        if (!sky)
        {
            float dens = fog0.a * 0.01;
            float k = fog1.y;
            float avg = 1.0;
            if (k > 1e-5)
            {
                float y0 = g_C.y - fog1.x;
                float dy = dn.y * dist;
                float x = k * dy;
                float e0 = exp(-clamp(k * y0, -30.0, 30.0));
                avg = e0 * (abs(x) < 1e-3 ? 1.0 - 0.5 * x : (1.0 - exp(-clamp(x, -30.0, 30.0))) / x);
            }
            float amount = 1.0 - exp(-max(dens * dist * avg, 0.0));
            col = lerp(col, fcol, saturate(amount));
        }
        if (sky)
            col = lerp(col, fcol, saturate(fog1.w) * exp(-max(dn.y, 0.0) * 5.0));
    }
    if ((fl & 64) != 0 && !sky)
    {
        float3 hz = lerp(fog0.rgb, atm.rgb, saturate(dn.y * 2.0));
        col = lerp(col, hz, saturate(1.0 - exp(-dist * atm.a * 0.0015)));
    }

    // rain on the lens, streaks and snow
    if ((fl & 8) != 0)
        col += float3(0.9, 0.95, 1.0) * drop_hl * 0.08 * (0.4 + dot(col, float3(0.33, 0.33, 0.33)));
    if ((fl & 16) != 0)
    {
        float s = rain_streaks(pf, t);
        col += rn2.rgb * s * rn1.w * (0.2 + 0.55 * dot(col, float3(0.33, 0.33, 0.33)));
    }
    if ((fl & 32) != 0)
        col += float3(1.0, 1.0, 1.0) * snow_flakes(pf, t) * rn1.w * 0.7;

    if ((fl & 1) != 0)
        col = grade(col, pf);
    col += trc.rgb;

    return float4(max(col, 0.0), sc.a);
}
)HLSL";

} // namespace cheat::world::fx
