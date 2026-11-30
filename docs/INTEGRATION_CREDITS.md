# Upcoming integration credits

These credits describe the private 0.3 release candidate. They do not imply that a published release includes this work.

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
