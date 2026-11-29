#pragma once
namespace gpu {
inline constexpr char kHdrUiHlsl[] = R"(
cbuffer P : register(b1) { float4 params; float4 unused; };
Texture2D<float4> image : register(t0);
SamplerState linear_sampler : register(s0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o; o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2,-2) + float2(-1,1), 0, 1); return o;
}
float4 ps(O i) : SV_Target {
    float4 ui = image.SampleLevel(linear_sampler, i.uv, 0);
    float3 code = saturate(ui.rgb / max(ui.a, 0.00001));
    float3 ui_linear = C2SdrToLinear(code);
    return float4(ui_linear * ui.a * params.x, ui.a);
}
)";
}  // namespace gpu
