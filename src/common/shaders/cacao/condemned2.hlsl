// Project integration (MIT). Preserve the renderer's reversed depth and MSAA surface.
#include "ffx_cacao.hlsl"

Texture2DMS<float> C2DepthMS : register(t0);
RWTexture2D<float> C2DepthOut : register(u0);
float C2SafeDepth(float depth) {
    return max(isfinite(depth) ? saturate(depth) : 0.0,
               max(-g_FFX_CACAO_Consts.DepthUnpackConsts.x / 65504.0, 1.0e-8));
}
[numthreads(8,8,1)]
void ResolveDepth(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= uint2(g_FFX_CACAO_Consts.DepthBufferDimensions))) return;
    C2DepthOut[pixel] = C2SafeDepth(g_DepthIn.Load(int3(pixel,0)));
}
[numthreads(8,8,1)]
void ResolveDepthMS(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= uint2(g_FFX_CACAO_Consts.DepthBufferDimensions))) return;
    C2DepthOut[pixel] = C2SafeDepth(C2DepthMS.Load(pixel,0));
}
