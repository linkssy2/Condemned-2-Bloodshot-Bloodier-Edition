# XeGTAO integration

Intel XeGTAO core is vendored without changes from commit
`a5b1686c7ea37788eeb3576b5be47f7c03db532c`:
[upstream](https://github.com/GameTechDev/XeGTAO/tree/a5b1686c7ea37788eeb3576b5be47f7c03db532c).
`XeGTAO.h`, `XeGTAO.hlsli` and `LICENSE` are upstream files. `condemned2.hlsl`
and `embed.py` are MIT project integration code. Include this LICENSE in binary
and source packages; the sample application and its assets are not needed.

Build: `python embed.py <build-directory>/xegtao_shader.h`. The generated header
provides `condemned2::kGtaoShader`. The project function
`condemned2::AmbientOcclusionShader(entry, quality)` selects quality (1/2/3) and
renames the entry to `main`, for `gpu::CompileHlsl(..., L"cs_6_0", ...)`.
The generated source needs no include handler or runtime shader files.

## Binding contract

All compute entries use `b0` = the upstream `XeGTAO::GTAOConstants` (96 bytes,
24 DWORDs), plus `s0` = point filter / clamp U,V,W / all mip levels. Include
`<cassert>` before the upstream C++ header. Constant offsets in bytes:

| Offset | Fields |
| --- | --- |
| 0 | ViewportSize int2, ViewportPixelSize float2 |
| 16 | DepthUnpackConsts float2, CameraTanHalfFOV float2 |
| 32 | NDCToViewMul float2, NDCToViewAdd float2 |
| 48 | NDCToViewMul_x_PixelSize float2, EffectRadius, EffectFalloffRange |
| 64 | RadiusMultiplier, Padding0, FinalValuePower, DenoiseBlurBeta |
| 80 | SampleDistributionPower, ThinOccluderCompensation, DepthMIPSamplingOffset, NoiseIndex int |

For the current host reverse-depth projection `viewZ = near / rawDepth`, set
`DepthUnpackConsts = {-near, 0}`. **Do not apply `1-depth` or linearize the input.**
The resolve entries sanitize clears/invalid values before the prefilter performs
linearization. Both near and EffectRadius must be in the same game view units.
Set NoiseIndex=0. In-place normal generation uses FP32 depth and FP32 arithmetic.
Use upstream default settings and two denoise passes as the initial baseline.

Every entry has `[numthreads(8,8,1)]`. W/H are actual render dimensions.

| Entry | SRVs | UAVs | Dispatch X,Y |
| --- | --- | --- | --- |
| ResolveDepth | t0 raw depth Texture2D<float> | u0 R32_FLOAT raw staging | ceil(W/8),ceil(H/8) |
| ResolveDepthMS | t0 raw depth Texture2DMS<float>, sample 0 | u0 R32_FLOAT raw staging | ceil(W/8),ceil(H/8) |
| PrefilterDepth | t0 sanitized raw staging | u0..u4: five R32_FLOAT pyramid mip views | ceil(W/16),ceil(H/16) |
| Main (quality 1/2/3) | t0 depth pyramid, all mips | u0 R8_UINT AO, u1 R8_UNORM edges | ceil(W/8),ceil(H/8) |
| Denoise | t0 R8_UINT AO, t1 R8_UNORM edges | u0 R8_UINT other AO | ceil(W/16),ceil(H/8) |
| DenoiseLast | t0 R8_UINT previous AO, t1 R8_UNORM edges | u0 R8_UINT final AO | ceil(W/16),ceil(H/8) |

Choose exactly one resolve and one quality entry. Main sample counts are 4/8/18
for low/medium/high. Run Denoise then DenoiseLast with AO resources ping-ponged;
the last pass removes upstream working-value scaling. Final visibility is
`Load(...).r / 255.0`; 1 means unoccluded. The runtime source adapter replaces
the core's four integer AO gathers with four clamped integer loads in the same
lane order. Some D3D12 drivers do not advertise gather support for R8_UINT.
The vendor files stay unchanged; an exact occurrence check rejects an
incompatible vendor update. AO still uses a UINT SRV, never an UNORM view.

Transition writes to NON_PIXEL_SHADER_RESOURCE before subsequent reads, insert
the required UAV ordering barriers, and restore guest graphics bindings after
compute. No entry reads its own output texture. The prefilter must dispatch all
edge-group threads because it uses group barriers; writes outside texture bounds
follow D3D12 UAV bounds behavior. Require W/H >=16 for the five mip chain.

Clear/far pixels become finite 65504-unit view depth and neutral AO. This is the
upstream prefilter depth limit even with its current FP32 macro configuration.
The integration must skip invalid scene depth/projection, menus and video, and
recreate resolution-dependent resources on resize. Applying AO to final color is
an approximation; it cannot separately reduce only the original ambient light.

## Credit snippet

Ambient occlusion uses **Intel XeGTAO**, by **Filip Strugar and Steve McCalla**,
under the MIT license. XeGTAO implements the GTAO research by **Jorge Jimenez,
Xian-Chun Wu, Angelo Pesce and Adrian Jarabo**, *Practical Realtime Strategies
for Accurate Indirect Occlusion* (2016).

[Implementation](https://github.com/GameTechDev/XeGTAO) ·
[Research](https://www.activision.com/cdn/research/Practical_Real_Time_Strategies_for_Accurate_Indirect_Occlusion_NEW%20VERSION_COLOR.pdf)
