#pragma once
namespace gpu {
// Extended guest display code -> linear scRGB. The native LUT remains the SDR reference.
inline constexpr char kHdrPresentationHlsl[] = R"(
float4 C2HdrSampleSdr(Texture2D<float4> image, SamplerState samplerState, float2 uv, float2 size) {
    // Native UNORM clips each texel before filtering, not the filtered HDR result.
    float2 pixel = uv * size - 0.5;
    float2 lower = (floor(pixel) + 0.5) / size;
    float2 upper = lower + 1.0 / size;
    float4 a = saturate(image.SampleLevel(samplerState, lower, 0));
    float4 b = saturate(image.SampleLevel(samplerState, float2(upper.x, lower.y), 0));
    float4 c = saturate(image.SampleLevel(samplerState, float2(lower.x, upper.y), 0));
    float4 d = saturate(image.SampleLevel(samplerState, upper, 0));
    return lerp(lerp(a, b, frac(pixel.x)), lerp(c, d, frac(pixel.x)), frac(pixel.y));
}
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
    // Restore luminance without recoloring the native graded highlight.
    float3 luma = float3(0.2126, 0.7152, 0.0722);
    float gain = 1.0 + dot(extra, luma) / max(dot(base, luma), 0.00001);
    float3 scene_linear = base * gain;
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
