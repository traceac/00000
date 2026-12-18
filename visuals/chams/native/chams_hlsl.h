#pragma once

namespace cheat::chams::native {

// The case numbers of ps_main follow k_styles in styles.h. mode carries more than the style: bits 0..7 the style,
// bits 8..19 the screen width / 16, bits 20..30 the screen height / 16. The pattern coordinates are measured from
// the screen center with the focal length of the default field of view: measured from the corner, the depth change
// of a tilted face multiplies the pixel offset and the patterns tear into diagonal streaks.
// Every derivative is taken once in ps_main, a style only reads Sh, so the switch stays a real branch.
constexpr char k_hlsl[] = R"HLSL(
cbuffer Cham : register(b13)
{
    float4 color;
    float4 glow;
    float time;
    int mode;
    float depth_scale;
    float depth_bias;
};

struct Out
{
    float4 c : SV_TARGET;
    float z : SV_DEPTH;
};

struct Sh
{
    float3 fill;
    float3 acc;
    float a;
    float3 N;
    float rim;
    float rp;
    float edge;
    float2 uv;
    float2 wp;
    float w;
    float F;
};

float3 screen_normal(float4 pos)
{
    float2 g = float2(ddx(pos.w), ddy(pos.w)) / max(abs(pos.w), 1e-6) * 480.0;
    return normalize(float3(g, 1.0));
}

// integer hash of the float bits
float hash21(float2 p)
{
    uint2 v = asuint(p) * 1664525u + 1013904223u;
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    v ^= v >> 16u;
    v.x += v.y * 1664525u;
    return float(v.x >> 8u) * (1.0 / 16777216.0);
}

float vnoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float fbm2(float2 p)
{
    float a = 0.0;
    float w = 0.5;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        a += w * vnoise(p);
        p = p * 2.02 + 7.3;
        w *= 0.5;
    }
    return a;
}

// fbm stretched to the whole 0..1 range
float nz(float2 p)
{
    return saturate((fbm2(p) - 0.5) * 2.2 + 0.5);
}

float3 hue_rot(float3 c, float h)
{
    float3 k = float3(0.57735, 0.57735, 0.57735);
    return c * cos(h) + cross(k, c) * sin(h) + k * dot(k, c) * (1.0 - cos(h));
}

float3 spectrum(float h)
{
    return saturate(abs(frac(h + float3(0.0, 0.6667, 0.3333)) * 6.0 - 3.0) - 1.0);
}

float3 lit(float3 fill, float3 N, float amb, float k)
{
    return fill * (amb + saturate(dot(N, normalize(float3(0.45, -0.70, 0.55)))) * k);
}

float3 spec(float3 fill, float3 N, float amb, float k, float p)
{
    float3 L = normalize(float3(0.50, -0.80, 0.35));
    float3 H = normalize(L + float3(0.0, 0.0, 1.0));
    return fill * (amb + saturate(dot(N, L)) * k) + pow(saturate(dot(N, H)), p);
}

// pattern coordinates in cells. A cell is unit studs in the world, kept between lo and hi pixels so it never turns
// to dust far away or to a wall up close. Both ends meet without a jump.
float2 patq(Sh s, float unit, float lo, float hi)
{
    float px = s.w / s.F;
    return s.wp / clamp(unit, lo * px, hi * px);
}

// x: distance to the cell edge (0 on the edge), yz: cell id
float3 hexcell(float2 p)
{
    float2 r = float2(1.0, 1.7320508);
    float2 h = r * 0.5;
    float2 a = p - r * floor(p / r) - h;
    float2 b = p - h - r * floor((p - h) / r) - h;
    float2 g = dot(a, a) < dot(b, b) ? a : b;
    float2 q = abs(g);
    float d = max(dot(q, float2(0.5, 0.8660254)), q.x);
    return float3(0.5 - d, p - g);
}

float3 thermal(float t)
{
    t = saturate(t);
    float3 c = lerp(float3(0.02, 0.00, 0.12), float3(0.35, 0.00, 0.55), smoothstep(0.00, 0.25, t));
    c = lerp(c, float3(0.90, 0.10, 0.15), smoothstep(0.25, 0.50, t));
    c = lerp(c, float3(1.00, 0.65, 0.05), smoothstep(0.50, 0.75, t));
    return lerp(c, float3(1.00, 1.00, 0.70), smoothstep(0.75, 1.00, t));
}
)HLSL" R"HLSL(
float4 st_flat(Sh s)
{
    return float4(s.fill, s.a);
}

float4 st_lit(Sh s)
{
    return float4(lit(s.fill, s.N, 0.32, 0.68), s.a);
}

float4 st_clay(Sh s)
{
    return float4(s.fill * (0.38 + saturate(s.N.y) * 0.35), s.a);
}

float4 st_glass(Sh s)
{
    float r = pow(abs(s.rim), 1.2);
    return float4(s.fill * (0.18 + r * 0.55), s.a * saturate(0.10 + r * 0.9));
}

float4 st_crystal(Sh s)
{
    return float4(spec(s.fill, s.N, 0.16, 0.45, 64.0), s.a * saturate(0.18 + s.rim * 0.7));
}

float4 st_ice(Sh s)
{
    return float4(s.fill * (0.22 + saturate(s.N.y * 0.4 + 0.2)), s.a * saturate(0.30 + s.rim * 0.55));
}

float4 st_toon(Sh s)
{
    float l = dot(s.N, normalize(float3(0.45, -0.70, 0.55)));
    float b = 0.34 + 0.28 * smoothstep(0.02, 0.08, l) + 0.38 * smoothstep(0.52, 0.58, l);
    float ink = saturate(s.edge * 3.0 + smoothstep(0.80, 0.92, s.rim));
    return float4(lerp(s.fill * b, s.fill * 0.06, ink), s.a);
}

float4 st_metal(Sh s)
{
    float3 R = float3(2.0 * s.N.z * s.N.x, 2.0 * s.N.z * s.N.y, 2.0 * s.N.z * s.N.z - 1.0);
    float horizon = smoothstep(0.40, 0.52, R.y * 0.5 + 0.5);
    float3 env = lerp(float3(0.10, 0.11, 0.13), float3(0.95, 0.97, 1.00), horizon);
    env += pow(saturate(R.x * 0.5 + 0.5), 10.0) * 0.55;
    float k = frac(s.wp.x * 0.9 + s.wp.y * 1.4);
    float band = smoothstep(0.0, 0.25, k) * (1.0 - smoothstep(0.45, 0.80, k));
    env *= 0.55 + 0.60 * band;
    env *= 0.75 + 0.25 * saturate(R.z * 0.5 + 0.5);
    float3 H = normalize(normalize(float3(0.50, -0.80, 0.35)) + float3(0.0, 0.0, 1.0));
    float3 c = env * lerp(float3(1.0, 1.0, 1.0), s.fill, 0.8) + pow(saturate(dot(s.N, H)), 120.0) * 1.2;
    return float4(c, s.a);
}

float4 st_checker(Sh s)
{
    float2 id = floor(patq(s, 0.32, 6.0, 30.0));
    float m = frac((id.x + id.y) * 0.5) * 2.0;
    return float4(lit(lerp(s.fill, s.fill * 0.22, m), s.N, 0.55, 0.45), s.a);
}

float4 st_stripes(Sh s)
{
    float2 q = patq(s, 0.28, 5.0, 22.0);
    float t = frac((q.x + q.y) * 0.5);
    float m = smoothstep(0.46, 0.50, t) - smoothstep(0.96, 1.0, t);
    return float4(lit(lerp(s.fill, s.fill * 0.14, m), s.N, 0.55, 0.45), s.a);
}

float4 st_dots(Sh s)
{
    float2 q = patq(s, 0.16, 4.0, 11.0);
    float2 g = float2(q.x + q.y, q.x - q.y) * 0.70711;
    float2 f = frac(g) - 0.5;
    float l = saturate(dot(s.N, normalize(float3(0.45, -0.70, 0.55))) * 0.7 + 0.45);
    float r = lerp(0.14, 0.62, l);
    float d = 1.0 - smoothstep(r - 0.08, r + 0.04, length(f));
    return float4(lerp(s.fill * 0.10, s.fill, d), s.a);
}

float4 st_camo(Sh s)
{
    float2 q = patq(s, 0.25, 8.0, 80.0);
    float n = nz(q + 3.0);
    float t1 = smoothstep(0.38, 0.41, n);
    float t2 = smoothstep(0.58, 0.61, n);
    float t3 = smoothstep(0.72, 0.75, nz(q * 1.5 + 11.0));
    float3 c = lerp(s.fill * 0.20, s.fill * 0.52, t1);
    c = lerp(c, s.fill * 0.88, t2);
    c = lerp(c, s.fill * 0.10, t3 * 0.8);
    return float4(lit(c, s.N, 0.62, 0.38), s.a);
}

float4 st_carbon(Sh s)
{
    float2 q = patq(s, 0.10, 3.0, 7.0);
    float2 id = floor(q);
    float2 f = frac(q);
    float strand = frac((id.x + id.y) * 0.5) < 0.25 ? f.x : f.y;
    float shade = 0.35 + 0.65 * sin(strand * 3.14159);
    float glint = pow(saturate(dot(s.N, normalize(float3(0.4, -0.6, 0.7)))), 3.0);
    float3 base = float3(0.09, 0.09, 0.10) + s.fill * 0.22;
    float3 c = base * (0.45 + shade * 1.2) + (float3(0.25, 0.25, 0.28) + s.fill * 0.35) * glint * shade;
    return float4(c, s.a);
}

float4 st_thermal(Sh s)
{
    float t = 0.12 + 0.40 * pow(saturate(s.N.z), 1.6) + 0.45 * nz(patq(s, 0.28, 6.0, 90.0) + time * 0.15) - 0.35 * s.edge;
    t *= 0.70 + 0.60 * dot(s.fill, float3(0.30, 0.59, 0.11));
    return float4(thermal(t), s.a);
}
)HLSL" R"HLSL(
float4 st_prism(Sh s)
{
    float3 c = hue_rot(s.fill, s.rim * 4.0 + s.edge * 2.0);
    c = lerp(c * 1.15, float3(1.0, 1.0, 1.0), s.rp * 0.35);
    return float4(c, s.a * saturate(0.20 + s.rim * 0.65));
}

float4 st_heat(Sh s)
{
    float2 q = patq(s, 0.50, 10.0, 90.0);
    float n = nz(q + float2(0.0, -time * 0.40));
    n = nz(q * 1.55 + n * 1.6 + time * 0.12);
    float flame = smoothstep(0.30, 0.70, n);
    float3 c = s.fill * (0.20 + flame * 1.00);
    c = lerp(c, lerp(s.fill, float3(1.0, 1.0, 1.0), 0.65), smoothstep(0.72, 1.0, flame) * 0.7);
    c += s.acc * s.rp * 0.5;
    return float4(c, s.a);
}

float4 st_core(Sh s)
{
    float e = nz(patq(s, 0.60, 8.0, 100.0) + float2(0.0, time * 0.25));
    float pulse = 0.85 + 0.15 * sin(time * 2.4);
    float3 c = s.fill * (0.28 + e * 0.80 * pulse);
    c = lerp(c, s.acc, pow(abs(s.rim), 3.0) * 0.6);
    c += pow(abs(s.rim), 6.0) * 0.5;
    return float4(c, s.a);
}

float4 st_neon(Sh s)
{
    float tube = pow(abs(s.rim), 1.4) * 0.9 + s.edge * 1.6;
    float hot = saturate(tube * tube);
    float3 c = s.fill * (0.55 + tube * 1.6);
    c = lerp(c, s.acc, hot * 0.35);
    c = lerp(c, float3(1.0, 1.0, 1.0), hot * 0.70);
    return float4(c, s.a * saturate(0.62 + tube * 0.4));
}

float4 st_plasma(Sh s)
{
    float2 q = patq(s, 0.42, 9.0, 90.0);
    float n = nz(q + float2(time * 0.22, -time * 0.16));
    float m = nz(q * 1.7 - n * 2.0 + time * 0.20);
    float vein = pow(saturate(1.0 - abs(2.0 * m - 1.0)), 5.0);
    float body = smoothstep(0.30, 0.85, n);
    float3 c = s.fill * (0.25 + body * 0.55);
    c += lerp(s.fill, s.acc, 0.7) * vein * 1.6;
    c = lerp(c, float3(1.0, 1.0, 1.0), vein * vein * 0.55);
    c += s.fill * s.rp * 0.4;
    return float4(c, s.a * saturate(0.70 + vein * 0.30 + s.rp * 0.3));
}

float4 st_hologram(Sh s)
{
    float scan = 0.5 + 0.5 * sin(s.uv.y * 1.15 - time * 7.0);
    float bar = smoothstep(0.96, 1.0, frac(s.uv.y * 0.0035 - time * 0.30));
    float fl = 0.90 + 0.10 * sin(time * 41.0 + s.uv.y * 0.02);
    float f = pow(abs(s.rim), 1.3);
    float3 c = s.fill * (0.55 + f * 0.8 + scan * 0.45) * fl;
    c += s.acc * bar * 0.7;
    c = lerp(c, float3(1.0, 1.0, 1.0), f * 0.18);
    return float4(c, s.a * saturate((0.28 + f * 0.6 + scan * 0.38 + bar * 0.4) * fl));
}

float4 st_aurora(Sh s)
{
    float2 q = patq(s, 0.45, 8.0, 120.0);
    float n = nz(q + float2(time * 0.10, time * 0.06));
    float k = frac(n * 1.2 + q.y * 0.40 - time * 0.12);
    float soft = smoothstep(0.0, 0.5, k) * (1.0 - smoothstep(0.5, 1.0, k));
    float sat = max(s.fill.r, max(s.fill.g, s.fill.b)) - min(s.fill.r, min(s.fill.g, s.fill.b));
    float3 col = lerp(spectrum(k) * 0.9, hue_rot(s.fill, (k - 0.5) * 2.6), saturate(sat * 2.0));
    float3 c = col * (0.30 + soft * 0.95);
    c = lerp(c, float3(1.0, 1.0, 1.0), soft * soft * 0.30);
    c += col * s.rp * 0.5;
    return float4(c, s.a * saturate(0.62 + soft * 0.3 + s.rp * 0.25));
}

float4 st_lava(Sh s)
{
    float2 q = patq(s, 0.55, 10.0, 100.0);
    float n = nz(q + float2(0.0, time * 0.05));
    float m = nz(q * 1.7 + n * 2.0);
    float crack = 1.0 - smoothstep(0.0, 0.10, abs(m - 0.5));
    float flow = 0.5 + 0.5 * sin(time * 2.0 + n * 8.0);
    float3 c = lerp(s.fill * 0.12, s.fill * 1.45 + float3(0.10, 0.06, 0.0), crack * (0.70 + 0.30 * flow));
    c = lerp(c, float3(1.0, 0.92, 0.70), pow(crack, 4.0) * 0.55);
    c += s.fill * s.rp * 0.45;
    return float4(c, s.a);
}

float4 st_shield(Sh s)
{
    float3 h = hexcell(patq(s, 0.31, 7.0, 40.0));
    float ln = 1.0 - smoothstep(0.0, 0.10, h.x);
    float r = hash21(h.yz);
    float tw = 0.5 + 0.5 * sin(time * 2.2 + r * 40.0);
    float sw = smoothstep(0.88, 1.0, 0.5 + 0.5 * sin(s.w * 0.7 - time * 3.2));
    float3 c = s.fill * (0.20 + 0.45 * r * tw);
    c += lerp(s.fill, s.acc, 0.6) * ln * (0.65 + 1.1 * s.rp);
    c += s.acc * sw * 0.25;
    c = lerp(c, float3(1.0, 1.0, 1.0), ln * s.rp * 0.4);
    return float4(c, s.a * saturate(0.30 + ln * 0.65 + s.rp * 0.45 + r * tw * 0.20 + sw * 0.15));
}

float4 st_galaxy(Sh s)
{
    float2 qn = patq(s, 0.36, 8.0, 100.0);
    float n1 = nz(qn + float2(time * 0.03, 0.0));
    float n2 = nz(qn * 2.0 - time * 0.05 + 5.0);
    float3 c = lerp(s.fill * 0.32, s.acc * 1.0, smoothstep(0.30, 0.75, n1)) * (0.50 + n2 * 1.1);
    float2 qs = patq(s, 0.045, 3.0, 8.0);
    float2 id = floor(qs);
    float2 f = frac(qs) - 0.5;
    float h = hash21(id);
    float2 o = float2(hash21(id + 7.7), hash21(id + 3.1)) - 0.5;
    float star = step(0.90, h) * (1.0 - smoothstep(0.0, 0.30, length(f - o * 0.6)));
    float tw = 0.6 + 0.4 * sin(time * 3.0 + h * 60.0);
    c += star * tw * 1.5;
    c += s.fill * s.rp * 0.35;
    return float4(c, s.a * saturate(0.80 + s.rp * 0.2));
}

float4 st_rainbow(Sh s)
{
    float h = time * 0.45 + (s.wp.x + s.wp.y * 0.6) * 0.30 + s.rim * 0.9;
    float3 c = lerp(s.fill, spectrum(h), 0.88) * (0.70 + 0.30 * saturate(s.N.z));
    c = lerp(c, float3(1.0, 1.0, 1.0), s.rp * 0.35);
    return float4(c, s.a);
}

float4 st_pulse(Sh s)
{
    float k = 0.5 + 0.5 * sin(time * 3.2);
    float3 c = s.fill * lerp(0.60, 1.15, k);
    c += lerp(s.fill, s.acc, 0.7) * s.rp * 0.9 * k;
    c = lerp(c, float3(1.0, 1.0, 1.0), s.rp * 0.45 * k);
    return float4(c, s.a * saturate(0.85 + s.rp * 0.15));
}
)HLSL" R"HLSL(
Out ps_main(float4 pos : SV_POSITION)
{
    int style = mode & 255;
    float2 cen = float2((mode >> 8) & 4095, (mode >> 20) & 2047) * 8.0;

    Sh s;
    s.fill = color.rgb;
    s.acc = glow.rgb;
    s.a = color.a;
    s.N = screen_normal(pos);
    s.rim = saturate(1.0 - saturate(s.N.z));
    s.rp = pow(abs(s.rim), 2.4);
    s.edge = saturate(length(fwidth(s.N)) * 2.2);
    s.uv = pos.xy;
    // pos.w is the view depth; the focal length belongs to the default 70 degree vertical field of view
    s.F = max(cen.y * 1.4286, 400.0);
    s.wp = (pos.xy - cen) * (pos.w / s.F);
    s.w = pos.w;

    float4 r;
    [branch] switch (style)
    {
    case 0: r = st_flat(s); break;
    case 1: r = st_lit(s); break;
    case 2: r = st_clay(s); break;
    case 3: r = st_glass(s); break;
    case 4: r = st_crystal(s); break;
    case 5: r = st_ice(s); break;
    case 6: r = st_prism(s); break;
    case 7: r = st_heat(s); break;
    case 8: r = st_core(s); break;
    case 9: r = st_toon(s); break;
    case 10: r = st_metal(s); break;
    case 11: r = st_checker(s); break;
    case 12: r = st_stripes(s); break;
    case 13: r = st_dots(s); break;
    case 14: r = st_camo(s); break;
    case 15: r = st_carbon(s); break;
    case 16: r = st_thermal(s); break;
    case 17: r = st_neon(s); break;
    case 18: r = st_plasma(s); break;
    case 19: r = st_hologram(s); break;
    case 20: r = st_aurora(s); break;
    case 21: r = st_lava(s); break;
    case 22: r = st_shield(s); break;
    case 23: r = st_galaxy(s); break;
    case 24: r = st_rainbow(s); break;
    default: r = st_pulse(s); break;
    }

    Out o;
    o.c = float4(saturate(r.rgb), saturate(r.a));
    o.z = saturate(pos.z * depth_scale + depth_bias);
    return o;
}
)HLSL";

} // namespace cheat::chams::native
