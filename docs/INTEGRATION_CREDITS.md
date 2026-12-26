# Integration credits

Credits for the 0.4 candidate and integrations retained from earlier releases.

## Wine and Proton setup

Thanks to [Darmemos](https://github.com/Darmemos) for the Wine and Proton setup fixes in [PR #22](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/pull/22).

## Audio comparison and ambience loops

- [Xenia Edge](https://github.com/has207/xenia-edge), heel, and its contributors: the XMA frame-decoder and XMP research investigated during the audio comparison. Examined revision: `810fceeb2eaa787bace2b3f3b6b73c7de0abe6cc`.
- [has207/FFmpeg](https://github.com/has207/FFmpeg), the Xenia Edge custom XMA-frame decoder, and the upstream FFmpeg contributors. The fixed comparison decoder was pinned to [`dfc5a3993b405f3a8b382756828cdfae06380c8b`](https://github.com/has207/FFmpeg/commit/dfc5a3993b405f3a8b382756828cdfae06380c8b); relevant earlier changes include [`3913ff9e5d6c15ee83f391fe64a547101d3f29c4`](https://github.com/has207/FFmpeg/commit/3913ff9e5d6c15ee83f391fe64a547101d3f29c4) and [`9307052d55795eec6346d800653d8c73f7c5ab56`](https://github.com/has207/FFmpeg/commit/9307052d55795eec6346d800653d8c73f7c5ab56).

The six tested original sounds produced identical aligned PCM with the existing decoder. The comparison exposed a separate whole-buffer looping problem in our playback code: pending decoded samples were not drained before repeating. The targeted correction keeps the existing production FFmpeg decoder. Edge's custom decoder was built for comparison, not bundled in the game. No XMP implementation was imported. This evidence does not establish accuracy for every sound, arbitrary subrange loops, or the complete hardware mixer.

## RexLiveless adaptation

[masterspike52/RexLiveless](https://github.com/masterspike52/RexLiveless), its upstream [SolarCookies/RexLiveless](https://github.com/SolarCookies/RexLiveless), and their contributors provide the Guide UI and replacement online-service client adapted locally. Examined revision: [`444ef71ba3ee906526e7b96a5f442ceb1a7836fc`](https://github.com/masterspike52/RexLiveless/commit/444ef71ba3ee906526e7b96a5f442ceb1a7836fc).

The adaptation connects it to the existing Xbox360XEXRecomp guest exports, controller input, achievements, ImGui rendering, and GPU texture lifetime. It does not adopt RexGlue's rendering or emulation runtime. Upstream authors retain credit for their code and assets; the project's MIT license does not relicense them.

The project owner confirmed on 2026-11-29 that permission covers distribution of the RexLiveless code and assets. The examined upstream revision has a key-icon license but no project-wide license; this confirmation does not relicense it under MIT. Preserve applicable notices for its dependencies and assets, including its key icons, nlohmann/json, stb, fonts and artwork.

The [provenance and release-notice inventory](REXLIVELESS_PROVENANCE.md) records the upstream check, permission confirmation, dependency licenses and embedded artwork.

Carry the relevant credits and links into the release description, repository page, source download, and packaged third-party notices when this work is released.

## Rendering integration

[TGP482/Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp), TGP482 and contributors: native Direct3D 11 and Vulkan backends, target-specific shader translation, and shader ownership across renderer changes, adapted from revision `7fb6bdcfbfb565ad6cb2b32502490a24165710a4`. [FCIP-XEXRecomp](https://github.com/TGP482/FCIP-XEXRecomp), revision `19938447eb14813ccc16782e035edc1888b32bd9`, was examined for its graphics-menu integration. The 0.4 Windows candidate offers API switching in Graphics > Display with confirmation and rollback. Direct3D 12 remains the default. HDR, CACAO and enhanced motion history are supported by all three Windows APIs. Linux retains the existing vkd3d-backed renderer. This credit does not imply that a published release includes these changes.

Microsoft [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.8.2505.1), version 1.8.2505.1, supplies DXIL and SPIR-V compilation. Khronos [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers/tree/v1.4.304) supplies Vulkan API declarations. Their license notices accompany packaged dependencies.

AMD [FidelityFX CACAO](https://github.com/GPUOpen-Effects/FidelityFX-CACAO), revision `0ddca95e6714727a252ead345591ca8f2598f261`, supplies the replacement ambient-occlusion implementation, including Intel's ASSAO-derived work and notices. Existing XeGTAO credits describe previous builds.
