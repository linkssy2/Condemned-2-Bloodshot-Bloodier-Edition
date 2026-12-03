#pragma once
namespace gpu {
// Extended guest display code -> linear scRGB. The native LUT remains the SDR reference.
inline constexpr char kHdrPresentationHlsl[] = R"(
float3 C2SdrToLinear(float3 c) {
    c = max(c, 0.0);
    float3 low = c / 12.92, high = pow((c + 0.055) / 1.055, 2.4);
    return float3(c.x <= 0.04045 ? low.x : high.x,
                  c.y <= 0.04045 ? low.y : high.y,
                  c.z <= 0.04045 ? low.z : high.z);
}
float3 C2HdrPresent(float3 original, float3 native_gamma_sdr, float4 hdr_params) {
    float3 base = C2SdrToLinear(saturate(native_gamma_sdr));
    // Unknown/video frames remain SDR even when the output itself is HDR.
    float3 source = float3(isfinite(original.x) ? clamp(original.x, 0.0, 64.0) : 0.0,
                          isfinite(original.y) ? clamp(original.y, 0.0, 64.0) : 0.0,
                          isfinite(original.z) ? clamp(original.z, 0.0, 64.0) : 0.0);
    float3 extra = hdr_params.y > 0.5 ?
        max(C2SdrToLinear(source) - C2SdrToLinear(saturate(source)), 0.0) : 0.0;
    float white = max(hdr_params.z, 0.01);
    float peak = max(hdr_params.w / white, 1.0);
    float3 scene_linear = base + extra;
    float maximum = max(scene_linear.r, max(scene_linear.g, scene_linear.b));
    if (maximum > 1.0) {
        float range = peak - 1.0;
        float mapped = range > 0.0001 ? 1.0 + range * (1.0 - exp(-(maximum - 1.0) / range)) : 1.0;
        scene_linear *= mapped / maximum;
    }
    return scene_linear * white;
}
)";
}
