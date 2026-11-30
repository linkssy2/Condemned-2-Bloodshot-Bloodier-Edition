# Bloodier Edition 0.2.2 — private RexLiveless candidate

This is a local release-preparation draft. Nothing has been published, and the previously sealed 0.2.2 packages remain unchanged. On 2026-11-29, the user confirmed permission covering RexLiveless code and assets. That confirmation does not turn the upstream project into an MIT-licensed project; its attribution and dependency notices remain included.

## Changes after the sealed 0.2.2 candidate

- **RexLiveless Guide integration:** the Xbox 360-style Guide uses the existing host UI, renderer, controller input and keyboard handling. Account, profile and service pages connect to the replacement service client. The adaptation retains the Xbox360XEXRecomp CPU and graphics runtime.
- **Opt-in online play:** Xbox Live and Instant Action become available only while an online account is authenticated and connected. Signed-out, failed and offline states retain the existing offline behavior. Native System Link remains separate. Offline profile identity, save ownership and local settings remain preserved.
- **Player Match matchmaking:** session advertisement, native Instant Action search, joining, readiness and match start were exercised with two real Windows game instances against a local mock directory. Both reached Deathmatch gameplay on Burnback Alley. This is not a production-service or internet multiplayer test.
- **Online compatibility fixes:** guest async completion, session membership and errors, QoS entry layout, and payloadless QoS listener enable/disable/release now follow the title's observed call paths. These include fixes found by running the actual game, beyond the synthetic session tests.
- **Ragdoll Changes setting:** the added ragdoll behavior can be disabled in the game settings. Focused tests cover persistence and safe release of active interactions when the setting changes.
- **Ambience loop correction:** whole-buffer looping drains pending decoded audio before repeating. Six comparison sounds produced identical aligned PCM with the existing decoder. The production FFmpeg decoder remains unchanged; the separate comparison decoder is not bundled.
- **Runtime update preparation:** setup verifies and reuses installed game data, rebuilding shaders and game code without extracting unchanged data again. Damaged or missing data and changed source files retain the normal verification/extraction path.

The [earlier 0.2.2 prompt and controller changes](RELEASE_NOTES_0.2.2.md) remain included. Ambient occlusion and HDR still default to Off. Diagnostics and mock UI data are opt-in; ordinary release launches do not enable them.

## Verification

The final Windows RexLiveless CTest suite passed 6/6 tests in 5.11 seconds. The native Linux combined settings/RexLiveless suite passed 7/7 in 1.24 seconds. The matchmaking fixture runs independent native clients with production guest session exports, the production HTTP client and real loopback UDP. It covers matching and nonmatching searches, capacity rejection, leave/delete, directory failure/recovery, and QoS listener state across processes.

Separately, two actual Windows titles used the same local mock account/session directory. Instant Action with Type: Player Match found the hosted match, both players appeared in the lobby, Ready replicated, and both titles entered Burnback Alley gameplay. Both remained in gameplay for approximately two minutes, and the host's scoreboard showed both players. Instant Action's default Ranked type correctly found no matching Player Match.

These results do not establish production account/service compatibility, internet or NAT traversal, ranked arbitration, sustained combat synchronization, match completion, voice chat, abrupt-host recovery, or native Linux/Proton multiplayer gameplay. The observed Windows recording-format error remains outside voice-chat acceptance. Full-session rejection is covered by the fixture; the real title's full-session selection behavior is not yet accepted. Existing campaign, hardware and platform limits still apply.

## Private package scope

The source candidate includes the patched SDK, the adapted RexLiveless source, explicitly selected UI assets, build rules, focused test code and the local fixture generator. It excludes private audio comparisons, optional Guide WAV files, original game inputs, generated title code, game DLL/SO files, fixture output, logs, account data, saves and personal settings. Source builds still require the user's supported game files and external development dependencies.

The source manifest records exact file hashes and the pinned upstream revisions. Passing content checks is not a license grant. No public release, release tag or upload is authorized by this preparation step.

## Credits

The Guide credits [masterspike52/RexLiveless](https://github.com/masterspike52/RexLiveless), [SolarCookies/RexLiveless](https://github.com/SolarCookies/RexLiveless) and their contributors; this adaptation is based on revision `444ef71ba3ee906526e7b96a5f442ceb1a7836fc`. Preserve its upstream credits and the individual notices for Selawik, Kenney Input Prompts, nlohmann/json and stb. A project-wide license was not present in the examined RexLiveless revision; the user's separate code-and-assets permission confirmation is recorded in the provenance document.

The audio comparison credits Xenia Edge, heel and its contributors, has207/FFmpeg, and upstream FFmpeg. Existing Xbox360XEXRecomp, game, XeGTAO and research acknowledgments remain applicable. See [integration credits and licensing status](INTEGRATION_CREDITS.md) for the pinned sources and permission record.
