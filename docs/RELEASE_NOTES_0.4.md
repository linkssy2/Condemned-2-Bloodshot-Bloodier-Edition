# Version 0.4

Changes since 0.3.1. Back up saves and settings before updating.

- Adds in-game Windows graphics API selection: Direct3D 12, Direct3D 11 and Vulkan. Apply uses a timed Keep/Revert preview, restores the previous renderer if initialization fails, and preserves Guide artwork through switches. Direct3D 12 remains the default.
- Extends HDR scene rendering and output, FidelityFX CACAO, and enhanced FP32 motion history to DX11 and Vulkan. HDR remains off by default; it requires an HDR-capable display with system HDR enabled. Unsupported output falls back safely.
- Replaces XeGTAO ambient occlusion with AMD FidelityFX CACAO, retaining Off/Low/Medium/High settings. AO remains off by default.
- Corrects high-resolution bloom sampling that could produce stripes around bright highlights at increased render scales, preserving the original native-resolution sampling.
- Corrects fractional render-scale scissor/clear and resolve coverage that could leave a thin horizontal line, including output sizes associated with 16:10 displays.
- Fixes clipped/downward-shifted Controls and text-language rows and their explanatory text.
- Fixes blank PlayStation and Nintendo Switch prompt artwork after the Guide font atlas rebuilds.
- Improves automatic controller-family detection when an Xbox-style SDL mapping is applied to identifiable PlayStation or Nintendo hardware. No manual prompt-family selector is required. Hardware hidden behind a virtual Xbox device cannot always be identified.
- Prevents the Windows screensaver or display sleep from interrupting the active, visible game during controller play; normal idle behavior returns when the game loses focus or closes.
- Fixes a Linux startup focus wait that could prevent a Wayland window from presenting its first frame. Later focus-loss pause behavior is preserved.

## Testing and platform status

The project owner tested DX12, DX11 and Vulkan and confirmed they look good with the new effects. Local Windows tests also covered HDR output, native scene/history routing, CACAO, in-level API switching and render-scale/MSAA changes. Shader, rendering, settings and packaging checks supplement this testing; they do not establish full-campaign or broad-GPU coverage.

Linux remains experimental and uses the existing Vulkan/vkd3d-backed DX12 renderer. The native Windows DX11/Vulkan API selector is not a native Linux backend selector. Linux builds and package checks are separate from Linux gameplay, HDR-display and Steam Deck acceptance.

Diagnostics and mock online-service behavior remain off in normal runs. Existing saves, prepared game data and update migration support are retained. Packages exclude playable game data, saves, logs and diagnostic captures; the documented launcher presentation assets remain included.

## Credits

Thanks to TGP482 and Xbox360XEXRecomp for the native renderer work, FCIP-XEXRecomp for the API-switching reference, AMD and Intel for FidelityFX CACAO/ASSAO, Microsoft for DirectXShaderCompiler, and Khronos for Vulkan-Headers. Earlier audio, gamma and RexLiveless credits remain included in [integration credits](INTEGRATION_CREDITS.md) and the packaged notices.
