// Condemned 2 integration. Project code is MIT; see LICENSE for Intel's core.
#define XE_GTAO_USE_HALF_FLOAT_PRECISION 0
#define XE_GTAO_FP32_DEPTHS
#define XE_GTAO_GENERATE_NORMALS_INPLACE
#define VA_SATURATE saturate
#include "XeGTAO.hlsli"

cbuffer C2GTAOConstants : register(b0) { GTAOConstants g_Consts; }
SamplerState g_PointClamp : register(s0);

// Each entry point uses only its own resources; register slots are reused.
Texture2D<float> g_RawDepth : register(t0);
Texture2DMS<float> g_RawDepthMS : register(t0);
Texture2D<float> g_WorkingDepth : register(t0);
Texture2D<uint> g_AO : register(t0);
Texture2D<float> g_Edges : register(t1);
RWTexture2D<float> g_Depth0 : register(u0);
RWTexture2D<float> g_Depth1 : register(u1);
RWTexture2D<float> g_Depth2 : register(u2);
RWTexture2D<float> g_Depth3 : register(u3);
RWTexture2D<float> g_Depth4 : register(u4);
RWTexture2D<uint> g_OutAO : register(u0);
RWTexture2D<unorm float> g_OutEdges : register(u1);

// Host depth is reversed, z = near / raw. Give clear/invalid pixels finite far
// depth before upstream division; its depth prefilter has a 65504-unit limit.
float C2SafeDepth(float raw) {
    return max(isfinite(raw) ? saturate(raw) : 0.0,
               max(-g_Consts.DepthUnpackConsts.x / 65504.0, 1.0e-8));
}
[numthreads(8, 8, 1)]
void ResolveDepth(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= uint2(g_Consts.ViewportSize))) return;
    g_Depth0[pixel] = C2SafeDepth(g_RawDepth.Load(int3(pixel, 0)));
}
[numthreads(8, 8, 1)]
void ResolveDepthMS(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= uint2(g_Consts.ViewportSize))) return;
    // One geometric surface per pixel; averaging samples invents false surfaces.
    g_Depth0[pixel] = C2SafeDepth(g_RawDepthMS.Load(pixel, 0));
}
[numthreads(8, 8, 1)]
void PrefilterDepth(uint2 thread : SV_DispatchThreadID,
                       uint2 local : SV_GroupThreadID) {
    // Every thread must reach the core's group barriers, including edge groups.
    XeGTAO_PrefilterDepths16x16(thread, local, g_Consts, g_RawDepth,
        g_PointClamp, g_Depth0, g_Depth1, g_Depth2, g_Depth3, g_Depth4);
}

float2 C2SpatialNoise(uint2 pixel) {
    uint index = HilbertIndex(pixel.x, pixel.y);
    // No TAA/motion vectors: deliberately use the same pattern every frame.
    return frac(0.5 + index * float2(0.75487766624669276005,
                                    0.56984029099805326591));
}
void C2Main(uint2 pixel, float slices, float steps) {
    if (any(pixel >= uint2(g_Consts.ViewportSize))) return;
    if (g_WorkingDepth.Load(int3(pixel, 0)) >= 65500.0) {
        // Working visibility is scaled by 1/1.5 until the final denoise pass.
        g_OutAO[pixel] = 170;
        g_OutEdges[pixel] = 0;
        return;
    }
    XeGTAO_MainPass(pixel, slices, steps, C2SpatialNoise(pixel), float3(0, 0, -1),
        g_Consts, g_WorkingDepth, g_PointClamp, g_OutAO, g_OutEdges);
}
[numthreads(8, 8, 1)]
void Main(uint2 pixel : SV_DispatchThreadID) {
#if C2_GTAO_QUALITY == 1
    C2Main(pixel, 1, 2);
#elif C2_GTAO_QUALITY == 2
    C2Main(pixel, 2, 2);
#else
    C2Main(pixel, 3, 3);
#endif
}
[numthreads(8, 8, 1)]
void Denoise(uint2 thread : SV_DispatchThreadID) {
    uint2 pixel = thread * uint2(2, 1);
    if (any(pixel >= uint2(g_Consts.ViewportSize))) return;
    XeGTAO_Denoise(pixel, g_Consts, g_AO, g_Edges, g_PointClamp, g_OutAO, false);
}
[numthreads(8, 8, 1)]
void DenoiseLast(uint2 thread : SV_DispatchThreadID) {
    uint2 pixel = thread * uint2(2, 1);
    if (any(pixel >= uint2(g_Consts.ViewportSize))) return;
    XeGTAO_Denoise(pixel, g_Consts, g_AO, g_Edges, g_PointClamp, g_OutAO, true);
}
