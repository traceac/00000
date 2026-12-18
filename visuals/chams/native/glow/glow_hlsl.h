#pragma once

namespace cheat::chams::native::glow {
constexpr char k_hlsl[] = R"HLSL(
cbuffer P : register(b0)
{
    float4 color;
    float2 texel;
    float2 dir;
    float radius;
    float strength;
    float power;
    float radius2;
    float4 color2;
    float strength2;
    float power2;
    float pad0;
    float pad1;
};

cbuffer Cham : register(b13)
{
    float4 cham_color;
    float4 cham_glow;
    float cham_time;
    int cham_mode;
    float cham_depth_scale;
    float cham_depth_bias;
};

Texture2D<float2> t0 : register(t0);
Texture2D<float2> t1 : register(t1);
SamplerState smp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VSOut vs_full(uint id : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}

float4 ps_mask(float4 p : SV_POSITION) : SV_TARGET
{
    float dead = cham_mode < 0 ? 1.0 : 0.0;
    return float4(1.0 - dead, dead, 0.0, 1.0);
}

float2 spread(float2 uv, float rad)
{
    float2 sum = 0.0;
    float wsum = 0.0;
    [unroll] for (int k = -10; k <= 10; ++k)
    {
        float t = (float)k / 10.0;
        float w = exp(-t * t * 3.2);
        sum += t0.SampleLevel(smp, uv + dir * texel * (t * rad), 0) * w;
        wsum += w;
    }
    return sum / wsum;
}

float2 ps_blur(VSOut i) : SV_TARGET
{
    float2 live = spread(i.uv, radius);
    float2 dead = spread(i.uv, radius2);
    return float2(live.x, dead.y);
}

float4 ps_comp(VSOut i) : SV_TARGET
{
    float2 m = t0.SampleLevel(smp, i.uv, 0);
    float2 b = t1.SampleLevel(smp, i.uv, 0);
    float g0 = saturate(b.x * strength) * (1.0 - m.x);
    float g1 = saturate(b.y * strength2) * (1.0 - m.y);
    g0 = pow(g0, power) * color.a;
    g1 = pow(g1, power2) * color2.a;
    return float4(color.rgb * g0 + color2.rgb * g1, saturate(g0 + g1));
}
)HLSL";
} // namespace cheat::chams::native::glow
