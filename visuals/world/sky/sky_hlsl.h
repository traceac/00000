#pragma once

namespace cheat::world::sky {

constexpr char k_hlsl[] = R"HLSL(
cbuffer SkyCB : register(b13)
{
    float4 m0;
    float4 m1;
    float4 m2;
    float4 m3;
    float4 vp;
    float4 vpz;
    float4 p0;
    float4 p1;
    float4 p2;
    float4 p3;
};

static const float PI = 3.14159265;

float hash11(float p)
{
    p = frac(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return frac(p);
}

float hash21(float2 p)
{
    float3 q = frac(float3(p.x, p.y, p.x) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}

float noise1(float x)
{
    float i = floor(x);
    float f = frac(x);
    float u = f * f * (3.0 - 2.0 * f);
    return lerp(hash11(i), hash11(i + 1.0), u);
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

float fbm3(float2 p)
{
    float s = 0.0;
    float a = 0.5;
    [unroll] for (int i = 0; i < 3; ++i)
    {
        s += a * vnoise(p);
        p = float2(p.x * 1.6 + p.y * 1.2, p.y * 1.6 - p.x * 1.2) + 17.3;
        a *= 0.5;
    }
    return s * 1.14;
}

float fbm5(float2 p)
{
    float s = 0.0;
    float a = 0.5;
    [unroll] for (int i = 0; i < 5; ++i)
    {
        s += a * vnoise(p);
        p = float2(p.x * 1.6 + p.y * 1.2, p.y * 1.6 - p.x * 1.2) + 17.3;
        a *= 0.5;
    }
    return s * 1.03;
}

float cloud_layer(float2 uv, float t, float cover, float scale, float2 wind, float warp, float soft, out float lit)
{
    float2 q = uv * scale + wind * t;
    float2 w = float2(fbm3(q * 0.55 + float2(3.1, 1.7)), fbm3(q * 0.55 + float2(8.3, 9.2) - wind * t * 0.5));
    q += (w - 0.5) * warp;
    float mass = fbm3(q * 0.35 + 5.0);
    float cv = saturate(cover + (mass - 0.5) * 0.9);
    float n0 = fbm5(q);
    float n1 = fbm5(q + float2(0.05, 0.09));
    float lo = 1.0 - cv;
    float d0 = smoothstep(lo, lo + soft, n0);
    float d1 = smoothstep(lo, lo + soft, n1);
    lit = saturate(0.5 + (d1 - d0) * 3.2);
    return d0;
}

float3 sky_base(float3 d)
{
    float h = saturate(d.y);
    float3 zen = float3(0.040, 0.050, 0.080);
    float3 mid = float3(0.110, 0.130, 0.175);
    float3 hor = float3(0.330, 0.365, 0.420);
    float3 c = lerp(hor, mid, smoothstep(0.0, 0.30, h));
    return lerp(c, zen, smoothstep(0.20, 0.95, h));
}

float bolt_path(float s, float seed)
{
    float x = (noise1(s * 5.0 + seed) - 0.5) * 0.30;
    x += (noise1(s * 13.0 + seed * 2.3) - 0.5) * 0.11;
    x += (noise1(s * 34.0 + seed * 4.1) - 0.5) * 0.035;
    x += (noise1(s * 80.0 + seed * 6.7) - 0.5) * 0.010;
    return x;
}

void lightning(float3 d, float t, float rate, float power, out float light, out float bolt)
{
    light = 0.0;
    bolt = 0.0;
    float period = clamp(60.0 / max(rate, 0.5), 0.9, 60.0);
    float k0 = floor(t / period);
    float az = atan2(d.x, d.z);
    float el = asin(clamp(d.y, -1.0, 1.0));
    float ce = cos(el);

    [unroll] for (int j = 0; j < 2; ++j)
    {
        float k = k0 - j;
        float start = (k + 0.05 + 0.75 * hash11(k * 3.713 + 11.0)) * period;
        float age = t - start;
        if (age > 0.0 && age < 1.8)
        {
            float az0 = (hash11(k * 5.217 + 23.0) * 2.0 - 1.0) * PI;
            float el0 = radians(32.0 + 38.0 * hash11(k * 7.931 + 37.0));
            float el1 = radians(1.5 + 7.0 * hash11(k * 9.347 + 53.0));
            float vis = step(0.28, hash11(k * 2.719 + 71.0));

            float fs = exp(-age * 34.0);
            fs += 0.80 * step(0.07, age) * exp(-max(age - 0.07, 0.0) * 22.0);
            fs += 0.50 * step(0.17, age) * exp(-max(age - 0.17, 0.0) * 18.0);
            float fa = 0.30 * exp(-age * 3.0);

            float daz = az - az0;
            daz -= 2.0 * PI * floor((daz + PI) / (2.0 * PI));
            float elc = 0.5 * (el0 + el1);
            float dv = el - elc;
            float ang2 = daz * daz * ce * cos(elc) + dv * dv;
            light += (fs + fa) * power * (0.20 + 1.15 * exp(-ang2 * 3.0));

            [branch] if (vis > 0.5 && age < 0.5)
            {
                float u = daz * ce;
                float s = (el0 - el) / max(el0 - el1, 0.01);
                if (s > -0.03 && s < 1.03)
                {
                    float sc = saturate(s);
                    float seed = k * 1.37 + 5.0;
                    float dx = abs(u - bolt_path(sc, seed));
                    float taper = smoothstep(-0.03, 0.05, s) * (1.0 - smoothstep(0.93, 1.03, s));
                    float b = (exp(-dx * dx / (2.0 * 0.0036 * 0.0036)) + 0.40 * exp(-dx / 0.034)) * taper;

                    [unroll] for (int bi = 0; bi < 3; ++bi)
                    {
                        float r0 = hash11(k * 11.1 + bi * 17.3 + 3.0);
                        float r1 = hash11(k * 13.7 + bi * 19.1 + 5.0);
                        float r2 = hash11(k * 17.9 + bi * 23.7 + 7.0);
                        float sb = 0.12 + 0.55 * r0;
                        float lb = 0.18 + 0.30 * r1;
                        float ds = s - sb;
                        if (ds > 0.0 && ds < lb)
                        {
                            float side = r2 < 0.5 ? -1.0 : 1.0;
                            float xb = bolt_path(sb, seed) + side * (0.35 + 0.8 * r1) * ds * 0.6;
                            xb += (noise1(ds * 28.0 + seed * 3.0 + bi) - 0.5) * 0.030 + (noise1(ds * 75.0 + seed * 5.0 + bi) - 0.5) * 0.012;
                            float dxb = abs(u - xb);
                            float mask = smoothstep(0.0, 0.02, ds) * (1.0 - smoothstep(0.6 * lb, lb, ds));
                            b += 0.60 * mask * (exp(-dxb * dxb / (2.0 * 0.0024 * 0.0024)) + 0.30 * exp(-dxb / 0.022));
                        }
                    }
                    bolt += b * fs;
                }
            }
        }
    }
    light += power * 0.10 * pow(saturate(noise1(t * 2.3)), 8.0);
}

)HLSL"
R"HLSL(
float hash31(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}

float vnoise3(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    float3 u = f * f * (3.0 - 2.0 * f);
    float a = hash31(i);
    float b = hash31(i + float3(1.0, 0.0, 0.0));
    float c = hash31(i + float3(0.0, 1.0, 0.0));
    float e = hash31(i + float3(1.0, 1.0, 0.0));
    float g = hash31(i + float3(0.0, 0.0, 1.0));
    float h = hash31(i + float3(1.0, 0.0, 1.0));
    float k = hash31(i + float3(0.0, 1.0, 1.0));
    float l = hash31(i + float3(1.0, 1.0, 1.0));
    return lerp(lerp(lerp(a, b, u.x), lerp(c, e, u.x), u.y), lerp(lerp(g, h, u.x), lerp(k, l, u.x), u.y), u.z);
}

float fbm3d(float3 p)
{
    float s = 0.0;
    float a = 0.5;
    [unroll] for (int i = 0; i < 5; ++i)
    {
        s += a * vnoise3(p);
        p = p * 2.03 + float3(17.1, 9.2, 13.7);
        a *= 0.5;
    }
    return s * 1.03;
}

float star_field(float3 d, float density, float t)
{
    float3 p = d * 120.0;
    float3 ip = floor(p);
    float3 fp = frac(p) - 0.5;
    float h = hash31(ip);
    float on = step(1.0 - density, h);
    float3 off = (float3(hash31(ip + 1.7), hash31(ip + 5.3), hash31(ip + 9.1)) - 0.5) * 0.5;
    float dist = length(fp - off);
    float tw = 0.65 + 0.35 * sin(t * (1.0 + 4.0 * hash31(ip + 3.3)) + h * 50.0);
    float mag = 0.35 + 1.4 * hash31(ip + 7.7);
    return on * smoothstep(0.15, 0.0, dist) * tw * mag;
}

// the engine sun, host sends its azimuth and elevation (radians)
float3 sun_dir()
{
    float ce = cos(p3.w);
    return float3(ce * sin(p3.z), sin(p3.w), ce * cos(p3.z));
}

float3 style_storm(float3 d, float t, float cover, float wind, float rate, float power)
{
    float light, bolt;
    lightning(d, t, rate, power, light, bolt);

    float up = max(d.y, 0.0);
    float above = smoothstep(0.0, 0.06, d.y);
    float lit_hi, lit_lo;
    float dens_hi = cloud_layer(d.xz / (up + 0.45) + 11.0, t, cover * 0.85, 1.25, float2(-0.012, 0.016) * wind, 0.9, 0.6, lit_hi) * above;
    float dens_lo = cloud_layer(d.xz / (up + 0.25), t, cover, 2.2, float2(0.020, 0.008) * wind, 1.35, 0.50, lit_lo) * above;

    float3 col = sky_base(d);
    float3 hi_col = lerp(float3(0.30, 0.33, 0.39), float3(0.13, 0.15, 0.19), dens_hi) * (0.6 + 0.6 * lit_hi);
    col = lerp(col, hi_col, dens_hi * 0.7);

    float3 lo_dark = float3(0.020, 0.023, 0.032);
    float3 lo_bright = float3(0.29, 0.32, 0.385);
    float shade = pow(saturate(1.0 - dens_lo), 2.0) * 0.55 + lit_lo * 0.45;
    float3 lo_col = lerp(lo_dark, lo_bright, shade);
    col = lerp(col, lo_col, dens_lo);

    float haze = exp(-up * 5.5);
    col = lerp(col, float3(0.30, 0.335, 0.385), haze * 0.50);

    float3 flash = float3(0.62, 0.72, 1.00);
    float tex = fbm3(d.xz / (up + 0.25) * 2.0 + t * 0.03);
    col += flash * light * 2.0 * (0.06 + 0.95 * dens_lo * (0.35 + 0.65 * tex) + 0.30 * dens_hi);
    col += flash * light * 0.35 * haze;
    col += float3(0.88, 0.92, 1.00) * bolt * 2.8;

    col *= lerp(1.0, 0.55, saturate(-d.y * 4.0));
    return col;
}

float3 style_clear(float3 d, float3 s, float t, float cover, float wind)
{
    float3 m = float3(-s.x, -s.y, s.z);
    float day = smoothstep(-0.10, 0.20, s.y);
    float night = 1.0 - day;
    float tq = s.y / 0.20;
    float twi = exp(-tq * tq);
    float h = saturate(d.y);
    float cs = dot(d, s);

    float3 zen = lerp(float3(0.004, 0.007, 0.022), float3(0.10, 0.27, 0.62), day);
    float3 hor = lerp(float3(0.018, 0.026, 0.055), float3(0.52, 0.70, 0.90), day);
    hor = lerp(hor, hor * float3(0.85, 0.62, 0.70), twi * 0.65);
    zen = lerp(zen, zen * float3(0.70, 0.55, 0.95), twi * 0.5);
    float3 col = lerp(hor, zen, pow(h, 0.42));

    float toward = pow(saturate(cs * 0.5 + 0.5), 5.0);
    float3 warm = lerp(float3(1.00, 0.42, 0.12), float3(1.00, 0.28, 0.40), saturate(0.5 - s.y * 4.0));
    col += warm * twi * toward * exp(-h * 3.2) * 2.6;
    col += warm * twi * pow(saturate(cs), 3.0) * exp(-h * 9.0) * 1.4;
    col += float3(0.30, 0.16, 0.45) * twi * (1.0 - toward) * exp(-h * 5.0) * 0.55;

    float up_sun = smoothstep(-0.12, 0.10, s.y);
    col += float3(1.00, 0.72, 0.42) * pow(saturate(cs), 18.0) * 0.55 * up_sun;
    col += float3(1.00, 0.80, 0.55) * pow(saturate(cs), 220.0) * 1.2 * up_sun;
    col += float3(1.00, 0.92, 0.75) * smoothstep(0.99955, 0.99985, cs) * 8.0 * smoothstep(-0.03, 0.06, s.y);

    float fade = smoothstep(0.0, 0.25, d.y);
    col += star_field(d, 0.020, t) * night * night * fade * float3(0.85, 0.90, 1.00) * 1.5;
    float cm = dot(d, m);
    float up_moon = smoothstep(-0.05, 0.10, m.y);
    col += float3(0.85, 0.90, 1.00) * smoothstep(0.9990, 0.99935, cm) * 2.2 * night * up_moon;
    col += float3(0.45, 0.55, 0.85) * pow(saturate(cm), 120.0) * 0.5 * night * up_moon;

    float above = smoothstep(0.0, 0.10, d.y);
    float lit;
    float dens = cloud_layer(d.xz / (d.y + 0.28) + 4.0, t, cover * 0.55, 1.5, float2(0.012, 0.006) * wind, 0.9, 0.45, lit) * above;
    float3 bright = lerp(float3(0.05, 0.06, 0.085), lerp(float3(1.00, 0.62, 0.42), float3(1.00, 0.99, 0.97), saturate(s.y * 3.5)), day);
    float3 shade = lerp(float3(0.012, 0.016, 0.030), float3(0.38, 0.45, 0.58), day) + warm * twi * 0.10;
    float silver = pow(saturate(cs), 6.0) * (1.0 - dens * 0.35);
    float3 ccol = lerp(shade, bright, saturate(lit * 0.9 + silver * 0.35));
    ccol += warm * twi * toward * 0.55 * lit;
    col = lerp(col, ccol, dens * 0.92);

    col = lerp(col, hor * 1.05 + warm * twi * toward * 0.2, exp(-h * 7.0) * 0.45);
    col *= lerp(1.0, 0.55, saturate(-d.y * 4.0));
    return col * 2.0;
}

)HLSL"
R"HLSL(
float3 style_vapor(float3 d, float3 s0, float t, float cover, float wind)
{
    float3 s = normalize(float3(s0.x, max(s0.y, 0.07), s0.z));
    float h = saturate(d.y);
    float3 top = float3(0.04, 0.015, 0.20);
    float3 mid = float3(0.50, 0.10, 0.58);
    float3 hor = float3(1.00, 0.32, 0.52);
    float3 col = lerp(hor, mid, smoothstep(0.0, 0.20, h));
    col = lerp(col, top, smoothstep(0.14, 0.80, h));

    float3 rt = cross(float3(0.0, 1.0, 0.0), s);
    rt = normalize(rt + float3(1e-4, 0.0, 0.0));
    float3 upv = normalize(cross(s, rt));
    float x = dot(d, rt);
    float y = dot(d, upv);
    float facing = step(0.0, dot(d, s));
    float r = length(float2(x, y));
    float R = 0.23;
    float body = smoothstep(R, R - 0.010, r) * facing;
    float stripes = smoothstep(0.30, 0.50, frac((y - R) * 22.0 + 0.015 * t));
    float cut = y < 0.0 ? lerp(1.0, stripes, saturate(-y / R * 1.4)) : 1.0;
    float3 sun_col = lerp(float3(1.00, 0.84, 0.28), float3(1.00, 0.18, 0.56), saturate(0.5 - y / R * 0.5));
    col += float3(1.00, 0.30, 0.62) * pow(saturate(dot(d, s)), 6.0) * 0.55 * exp(-h * 1.5);
    col = lerp(col, sun_col * 2.2, body * cut);

    float2 cu = float2(d.x / (d.y + 0.30) * 0.55 + t * 0.006 * wind, d.z / (d.y + 0.30) * 2.4);
    float cn = fbm3(cu);
    float dens = smoothstep(0.62 - cover * 0.22, 0.95, cn) * smoothstep(0.0, 0.10, d.y);
    float3 ccol = lerp(float3(0.42, 0.08, 0.50), float3(1.00, 0.55, 0.78), saturate(pow(saturate(dot(d, s)), 2.0) + 0.25));
    col = lerp(col, ccol * 1.1, dens * 0.8);

    col += star_field(d, 0.016, t) * smoothstep(0.20, 0.70, h) * float3(1.0, 0.80, 1.00) * 1.3;
    col += float3(0.25, 0.90, 1.00) * exp(-abs(d.y) * 55.0) * 0.55;
    col *= lerp(1.0, 0.35, saturate(-d.y * 5.0));
    return col * 1.3;
}

float3 style_aurora(float3 d, float3 s0, float t, float cover, float wind)
{
    float h = saturate(d.y);
    float3 col = lerp(float3(0.010, 0.026, 0.045), float3(0.002, 0.005, 0.018), smoothstep(0.0, 0.65, h));
    col += float3(0.02, 0.09, 0.10) * exp(-h * 7.0);

    float fade = smoothstep(0.0, 0.16, d.y);
    col += star_field(d, 0.024, t) * fade * float3(0.85, 0.92, 1.00) * 1.7;
    float3 m = normalize(float3(-s0.x, 0.30 + 0.25 * abs(s0.y), s0.z));
    float cm = dot(d, m);
    col += float3(0.88, 0.92, 1.00) * smoothstep(0.99895, 0.99935, cm) * 2.4;
    col += float3(0.40, 0.55, 0.90) * pow(saturate(cm), 90.0) * 0.55;

    float az = atan2(d.x, d.z);
    float3 ring = float3(cos(az), sin(az), 0.0);
    float3 aur_col = float3(0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 3; ++i)
    {
        float fi = (float)i;
        float e0 = 0.20 + 0.10 * sin(az * 2.0 + t * 0.05 * wind + fi * 2.1) + 0.05 * sin(az * 5.0 - t * 0.09 * wind + fi * 4.7) + fi * 0.09;
        float y = d.y;
        float lower = smoothstep(e0 - 0.030, e0, y);
        float upper = exp(-max(y - e0, 0.0) * (5.5 + 1.5 * fi));
        float rays = vnoise3(float3(ring.xy * 11.0, fi * 5.3 + t * 0.18));
        rays = 0.20 + 0.95 * pow(max(rays, 0.0), 1.4);
        float drift = 0.40 + 0.60 * vnoise3(float3(ring.xy * 2.4, t * 0.04 + fi * 9.1));
        float gap = smoothstep(0.30, 0.62, vnoise3(float3(ring.xy * 1.6, fi * 3.7 + t * 0.012)));
        float amt = lower * upper * rays * drift * gap;
        float3 g = lerp(float3(0.10, 1.00, 0.35), float3(0.55, 0.15, 1.00), saturate((y - e0) * 3.2 - 0.12 + fi * 0.10));
        aur_col += g * amt * (1.0 - 0.18 * fi);
    }
    col += aur_col * 1.25 * smoothstep(0.0, 0.05, d.y);

    col *= lerp(1.0, 0.55, saturate(-d.y * 4.0));
    return col * 1.7;
}

float3 style_nebula(float3 d, float3 s, float t, float cover, float wind)
{
    float3 p = d * 2.2;
    float tt = t * 0.004 * wind;
    float n1 = fbm3d(p + tt);
    float n2 = fbm3d(p * 1.7 + 7.3 + n1 * 1.5);
    float n3 = fbm3d(p * 0.8 - 3.1 + n2 * 0.8);
    float dens = smoothstep(0.34, 0.86, n1 * 0.6 + n2 * 0.4);
    float3 c1 = float3(0.70, 0.06, 0.85);
    float3 c2 = float3(0.05, 0.40, 1.00);
    float3 c3 = float3(1.00, 0.45, 0.12);
    float3 neb = lerp(c1, c2, smoothstep(0.30, 0.80, n3));
    neb = lerp(neb, c3, pow(saturate(n2 * 1.2 - 0.35), 3.0) * 0.8);
    float3 col = float3(0.004, 0.005, 0.014) + neb * dens * dens * (0.7 + cover);

    float3 axis = normalize(float3(0.35, 0.85, 0.40));
    float bq = dot(d, axis) * 3.2;
    float band = exp(-bq * bq);
    float dust = fbm3d(p * 3.0 + 11.0);
    float3 glow = lerp(float3(0.55, 0.30, 0.95), float3(0.30, 0.65, 1.00), smoothstep(0.3, 0.7, n3));
    col += glow * band * smoothstep(0.30, 0.85, dust) * 0.34;
    col *= 1.0 - 0.60 * band * smoothstep(0.55, 0.9, fbm3d(p * 5.0 + 3.0));
    col += star_field(d, 0.030 + band * 0.060, t) * float3(0.90, 0.93, 1.00) * 1.8;
    col += star_field(d * 1.7 + 4.0, 0.012, t) * float3(1.00, 0.85, 0.70) * 1.2;
    col *= lerp(1.0, 0.7, saturate(-d.y * 3.0));
    return col * 1.5;
}

float3 style_overcast(float3 d, float3 s, float t, float cover, float wind)
{
    float h = saturate(d.y);
    float day = smoothstep(-0.15, 0.25, s.y);
    float3 zen = lerp(float3(0.010, 0.012, 0.020), float3(0.24, 0.27, 0.32), day);
    float3 hor = lerp(float3(0.020, 0.024, 0.035), float3(0.52, 0.55, 0.60), day);
    float3 col = lerp(hor, zen, pow(h, 0.5));

    float above = smoothstep(0.0, 0.07, d.y);
    float l1, l2;
    float d1 = cloud_layer(d.xz / (d.y + 0.35) + 2.0, t, 0.70 + cover * 0.18, 0.9, float2(0.008, 0.004) * wind, 0.8, 0.95, l1) * above;
    float d2 = cloud_layer(d.xz / (d.y + 0.22) + 9.0, t, 0.62 + cover * 0.22, 1.7, float2(-0.014, 0.010) * wind, 1.1, 0.85, l2) * above;
    float3 dark = lerp(float3(0.010, 0.012, 0.020), float3(0.19, 0.21, 0.25), day);
    float3 light = lerp(float3(0.030, 0.035, 0.050), float3(0.64, 0.67, 0.72), day);
    l1 = 0.5 + (l1 - 0.5) * 0.55;
    l2 = 0.5 + (l2 - 0.5) * 0.55;
    col = lerp(col, lerp(dark, light, l1), d1 * 0.85);
    col = lerp(col, lerp(dark * 0.9, light * 0.85, l2), d2 * 0.80);

    float cs = dot(d, s);
    col += float3(1.00, 0.92, 0.80) * pow(saturate(cs), 10.0) * 0.45 * smoothstep(0.0, 0.2, s.y) * (1.0 - d1 * 0.75);
    col = lerp(col, hor * 1.05, exp(-h * 6.0) * 0.55);
    col *= lerp(1.0, 0.6, saturate(-d.y * 4.0));
    return col * 1.9;
}

float4 ps_main(float4 pos : SV_POSITION) : SV_TARGET
{
    int fl = (int)(p0.z + 0.5);
    if ((fl & 2) != 0 && asint(p0.w) > 0)
        discard;

    float2 res = vp.zw;
    if (res.x < 2.0 || res.y < 2.0)
        res = p3.xy;
    float2 uv = (pos.xy - vp.xy) / max(res, 1.0);
    float nx = uv.x * 2.0 - 1.0;
    float ny = 1.0 - uv.y * 2.0;
    float3 d = cross(m0.xyz - nx * m3.xyz, m1.xyz - ny * m3.xyz);
    if (dot(d, m3.xyz) < 0.0)
        d = -d;
    float dl = length(d);
    d = dl > 1e-8 ? d / dl : normalize(float3(nx, ny, 1.0));

    if ((fl & 1) != 0)
        return float4(d * 0.5 + 0.5, 1.0);

    float t = p0.x;
    float cover = saturate(p1.x);
    float wind = p1.y;
    int mode = (int)(p0.y + 0.5);
    float3 s = sun_dir();

    float3 col;
    [branch] if (mode == 1)
        col = style_clear(d, s, t, cover, wind);
    else if (mode == 2)
        col = style_vapor(d, s, t, cover, wind);
    else if (mode == 3)
        col = style_aurora(d, s, t, cover, wind);
    else if (mode == 4)
        col = style_nebula(d, s, t, cover, wind);
    else if (mode == 5)
        col = style_overcast(d, s, t, cover, wind);
    else
        col = style_storm(d, t, cover, wind, p1.z, p1.w);

    col *= p2.xyz * p2.w;
    col = col / (1.0 + col);
    return float4(saturate(col), 1.0);
}
)HLSL";

} // namespace cheat::world::sky
