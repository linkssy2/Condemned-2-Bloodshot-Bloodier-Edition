# Bloodier Edition 0.1

[Project home](../README.md) · [Install](INSTALL.md) · [Controls](../CONTROLS.md)

**Version 0.1 — first public early release.** **Condemned 2 Bloodshot: Bloodier Edition** brings the original game to native Windows with portable setup, mouse and keyboard controls, and integrated PC settings. A separate native Linux build is included as experimental. Expect bugs and hardware differences.

## Downloads and installation

Choose **Condemned2-BloodierEdition-0.1-Windows.zip** for Windows, **Condemned2-BloodierEdition-0.1-Linux-experimental.tar.gz** for native Linux, or **Condemned2-BloodierEdition-0.1-Source.zip** for development. **SHA256SUMS.txt** lists the archive checksums.

For Windows, extract into a new empty folder, put your supported ISO and matching title update in **assets**, then open **Condemned 2 Bloodier Edition.exe** and choose **Prepare game**. Setup includes shader and game-code preparation. When it finishes, choose **Play** or use **Condemned2.exe** directly. Follow the [full installation guide](INSTALL.md), including [save transfer](INSTALL.md#saves-and-settings) when upgrading.

## Included

- An animated launcher using the game's menu presentation and an integrated Bloodier Edition title.
- Automatic source verification, title-update application, shader preparation, and game-code preparation.
- A direct game executable alongside the launcher.
- An optional GitHub release check beneath **Refresh files** in the launcher, with manual download and installation.
- A **Diagnostic run** checkbox, off by default, for launch-specific troubleshooting logs, frame captures, and crash dumps.
- Raw mouse look, rebindable primary and alternate controls, a dedicated gun-melee binding, and keyboard/mouse prompts.
- Mouse interaction with menu arrows, sliders, and scrollbars, including pause information and Extras.
- Investigation controls for held examination, evidence choices, stacked decisions, the forensic tool wheel, camera, and GPS.
- Integrated Audio, Graphics, Controls, and Saves pages with keyboard and controller navigation.
- Display, frame-rate, render-quality, camera, HUD, and cinematic options.
- Opt-in experimental Match display, 21:9, and 32:9 presentation, with centered menus and HUD. Original 16:9 remains the default.
- Native quick-save/load bindings and checkpoint history.
- Work on FMV playback, prompt switching, tool-wheel feedback, pause-menu ambience after saving settings, and directional input that could remain latched across a menu transition.

## Early-release limits

This is **not a claim of a fully tested campaign**. Testing has covered selected scenes and features, together with focused automated checks. Coverage varies by feature, and automated fixtures do not replace live testing on your hardware.

- Later chapters, all weapons, every controller model, and every frame-rate setting have not been exhaustively tested.
- Multiplayer functionality is not advertised as supported by this release.
- [Ultrawide modes](INSTALL.md#experimental-ultrawide) await physical hardware acceptance. Internal rendering remains based on output height and is resampled horizontally; this does not guarantee full native-width rendering detail. Original world-marker visibility limits can hide peripheral markers, and some scenes or menus may need further work.
- A frame-rate cap is a target, not a guarantee. GPU-specific pipelines can still be prepared during play.
- Some original presentation and game behavior remain unchanged, and bugs may still be present.
- Native Linux is experimental and separately built. Steam Deck acceptance is outstanding.

Back up your saves before upgrading. See [installation and save transfer](INSTALL.md).

## What the download contains

The unprepared release includes the launcher, runtime and setup components, plus presentation artwork, fonts, and icons. It excludes the ISO, title update, playable game data, prebuilt guest-code DLL/SO, recorded logs, captures, and test output. Unused Python development helpers are omitted from the player package; the source release retains tests and verification tools. You provide the supported original game files during setup.

New project code uses the [MIT License](../LICENSE); original game assets and third-party components retain their respective rights and licenses.

## Credits

Built with **[Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp)** by **[TGP482](https://github.com/TGP482)**. Credit to Monolith Productions and SEGA for the original game, and to the SDK and dependency contributors. See the [full credits and licensing](../README.md#credits-and-licensing).

## Feedback

Report the release version, operating system, GPU, input device, chapter/checkpoint, and a reproducible sequence in an [issue](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues). A short recording is useful for audio, animation, or input problems. Do not attach copyrighted game files.
