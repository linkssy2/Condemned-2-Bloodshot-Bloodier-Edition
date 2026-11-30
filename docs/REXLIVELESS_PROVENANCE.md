# RexLiveless provenance and release notices

This records the local 0.2.2 candidate audit on 2026-11-29. It distinguishes upstream license evidence from the project owner's permission confirmation.

## Guide and service-client code

The adaptation uses [masterspike52/RexLiveless](https://github.com/masterspike52/RexLiveless) at [`444ef71ba3ee906526e7b96a5f442ceb1a7836fc`](https://github.com/masterspike52/RexLiveless/tree/444ef71ba3ee906526e7b96a5f442ceb1a7836fc), with local changes for Xbox360XEXRecomp. GitHub identifies that repository as a fork of [SolarCookies/RexLiveless](https://github.com/SolarCookies/RexLiveless). Credit both projects and their contributors; the fork relationship alone does not establish authorship of every file.

The fresh GitHub API response put masterspike52's current `main` at that same pinned revision. Its complete tree contains no project-wide license, and GitHub reports `license: null`. The other upstream's current revision, `885cab97685306890e28e174b33371b2453895a4`, likewise has no project-wide license identified. The README describes compiling the client into another project, but does not provide license terms. No redistribution grant was located in the examined repository documentation or license-related issue search. This project's MIT license does not apply to upstream RexLiveless code.

On 2026-11-29 the Bloodier Edition project owner confirmed that permission covers redistribution of the RexLiveless code and assets. Release preparation relies on that confirmation; no formal project-wide license or separate public grant was located in the examined upstream repository. Preserve upstream attribution and dependency notices. Do not describe the upstream code or artwork as MIT-licensed.

## Bundled components

| Component | Local source | Evidence and notice to preserve |
| --- | --- | --- |
| Selawik regular, semibold, and light | `third_party/rexliveless/assets/fonts` | Microsoft Corporation, SIL Open Font License 1.1. Include the complete `OFL.txt` copyright and license with binaries and source. Selawik is a reserved font name. |
| Input Prompts 1.5A | `third_party/rexliveless/assets/keys` | Kenney, CC0, as recorded in `LICENSE.txt`. Preserve that provenance file; attribution is optional under the stated terms. |
| Default gamerpics 0–8 | `third_party/rexliveless/assets/gamerpics` | Upstream credits u/EKAJ13's [Xbox 360 gamerpic recreations](https://www.reddit.com/r/xboxone/comments/6fovrc/ive_been_recreating_some_of_the_old_xbox_360/). The local README provides attribution, not a license. Distribution relies on the project owner's permission confirmation above. |
| Guide and platform icons | `third_party/rexliveless/assets/icons` | Twenty PNGs are embedded by `src/assets.cpp`. No creator/license provenance was found in the vendored tree. Distribution relies on the project owner's permission confirmation above. |
| nlohmann/json 3.11.3 | `third_party/rexliveless/third_party/nlohmann/json.hpp` | Niels Lohmann and contributors, MIT. Preserve the header's copyright/SPDX notice and the complete [3.11.3 MIT license](https://github.com/nlohmann/json/blob/v3.11.3/LICENSE.MIT). |
| stb_image / stb_image_write | `third_party/rexliveless/third_party/stb` | Sean Barrett and contributors, dual MIT/public-domain terms included at the end of each header. Preserve those notices. |

`assets/gamerpics/Jlnrtht.jpeg` is not referenced by the compiled asset table; omit it from the source candidate rather than exporting unused artwork with unverified provenance. No Guide sound WAVs are present or embedded in this candidate. Adding optional sounds later requires a separate provenance check.

The font, icon, gamerpic and key images are compiled into the host executable. An audit that checks only loose files cannot establish that a binary contains no third-party presentation assets. These are separate from playable Condemned 2 disc content. The game-asset audit must still exclude retail executables, archives, cinematics, audio, textures, saves and shader caches from downloads.

## Packaging checks

- Include this document and [integration credits](INTEGRATION_CREDITS.md) in the private source candidate and packaged notices.
- Preserve the Selawik, Kenney, JSON and stb notices in both Windows and Linux packages, including when their assets/code are embedded.
- Export the required vendored sources and only the explicitly required presentation inputs. Do not label the entire vendored tree MIT.
- Exclude mock-server state, accounts, tokens, captures, logs, diagnostics, test output and local configuration. Normal launcher startup must not enable mock mode or traces.
- Keep the mock/custom-server warning when someone deliberately selects that mode. A warning is not evidence of a debug build.
- Preserve the distinction between the owner's permission confirmation and the licenses actually present upstream; neither changes the licensing of other third-party components.
