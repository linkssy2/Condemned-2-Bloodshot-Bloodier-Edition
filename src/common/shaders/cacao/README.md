# FidelityFX CACAO test integration

Source: https://github.com/GPUOpen-Effects/FidelityFX-CACAO
Pinned revision: `0ddca95e6714727a252ead345591ca8f2598f261`.
Copyright AMD and Intel; see LICENSE and the notices in each source file.

The upstream HLSL, constants helper and definitions are retained; legacy copyright
comment encodings were normalized to UTF-8. The project adapter resolves the
renderer’s reversed MSAA depth, generates normals, prepares four deinterleaved
depth slices and mip levels, generates AO, performs two edge-sensitive blur passes,
and applies the result before native additive lighting and HUD rendering.
Low/Medium/High use upstream Q0/Q1/Q2. No temporal jitter or adaptive Q3 is enabled.

Constants and descriptors use the renderer’s frame-owned allocation. Resource
retirement follows its GPU fence, including disabling AO and changing resolution.
The user-facing control remains Off/Low/Medium/High, default Off. RGB is multiplied
by the restrained AO visibility; native alpha is preserved. Failures disable AO
for that session rather than replacing or corrupting native lighting.

Run `tools/verify_ambient_occlusion.cmd` for production shader execution against
flat, corner and clear-depth geometry, odd dimensions, 16:10, MSAA and all qualities.
Game-scene visual acceptance and performance comparisons remain separate from
those synthetic GPU checks.
