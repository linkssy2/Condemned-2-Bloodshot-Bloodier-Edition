#pragma once

namespace gpu {

inline constexpr char kResolveHlsl[] = R"(
cbuffer R : register(b0) {
    float4 src_rect; float4 opts;
#if DISPLAY_GAMMA
    float4 gamma_ramp[256];
#if HDR_OUTPUT
    float4 hdr_params;
#endif
#endif
};
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2(id & 1, id >> 1);
    o.p = float4(t.x * 2 - 1, 1 - t.y * 2, 0, 1);
    o.uv = src_rect.xy + t * src_rect.zw;
    return o;
}
#if MS
Texture2DMS<float4> img : register(t0);
#else
Texture2D<float4> img : register(t0);
SamplerState ls : register(s0);
#endif
float4 ps(O i) : SV_Target {
    int2 at = int2(i.uv);
#if MS
    float4 c = 0;
    for (uint s = 0; s < uint(opts.x); s++) c += img.Load(at, s);
    c /= opts.x;
#elif FILTER
    float2 size;
    img.GetDimensions(size.x, size.y);
    float4 c = img.SampleLevel(ls, i.uv / size, 0);
#else
    float4 c = img.Load(int3(at, 0));
#endif
    // depth is held reversed
    c = opts.y != 0 ? 1 - c.xxxx : c;
    c.rgb *= opts.z != 0 ? opts.z : 1;
    c *= opts.w != 0 ? opts.w : 1;
#if BYTE_ALPHA
    c.a = round(saturate(c.a) * 255.0) / 255.0;
#endif
#if DISPLAY_GAMMA
    float3 original = c.rgb;
    float4 reference = c;
#if HDR_OUTPUT && FILTER && !MS
    if (hdr_params.x != 0 && hdr_params.y > 0.5) {
        reference = C2HdrSampleSdr(img, ls, i.uv / size, size);
        reference = opts.y != 0 ? 1 - reference.xxxx : reference;
        reference.rgb *= opts.z != 0 ? opts.z : 1;
        reference *= opts.w != 0 ? opts.w : 1;
    }
#endif
    float3 p = saturate(reference.rgb) * 255;
    uint3 lo = uint3(p), hi = min(lo + 1, 255);
    float3 t = p - lo;
    c.r = lerp(gamma_ramp[lo.r].r, gamma_ramp[hi.r].r, t.r);
    c.g = lerp(gamma_ramp[lo.g].g, gamma_ramp[hi.g].g, t.g);
    c.b = lerp(gamma_ramp[lo.b].b, gamma_ramp[hi.b].b, t.b);
#if HDR_OUTPUT
    if (hdr_params.x != 0) c.rgb = C2HdrPresent(original, c.rgb, hdr_params);
#endif
#endif
    return c;
}
)";

}  // namespace gpu
