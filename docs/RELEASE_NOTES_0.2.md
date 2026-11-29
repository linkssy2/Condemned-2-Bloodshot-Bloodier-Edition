# Bloodier Edition 0.2

[Project home](../README.md) · [Install and upgrade](INSTALL.md) · [Controls](../CONTROLS.md) · [0.1 release notes](RELEASE_NOTES_0.1.md)

**Version 0.2 — an early update focused on display gamma, menu input, and Spanish text support.** This release retains the portable Windows setup and experimental native Linux package introduced in 0.1. Expect bugs and hardware differences.

## Changes since 0.1

- **Native Xbox 360 HDTV display gamma:** final presentation now uses the display-converted gamma table produced by the game's original code. The previous version applied the game's brightness adjustment without that console display conversion. This restores the native HDTV conversion path while retaining the brightness slider. The table is applied once, after rendering; this does not add HDR support.
- **Inline keyboard-prompt spacing:** badges such as **Tab** now fit inside the native hint's reserved space, with padding from the surrounding words. Long binding labels fit within the available space; controller prompts keep their original layout.
- **Controller menu cursor:** controller input hides the mouse cursor in native and PC menus. Real mouse movement, mouse buttons, the wheel, or keyboard input restores it. An idle connected controller does not take over the cursor.
- **Spanish text and subtitles:** **Options > Controls > Text language** offers **English / Español** using the original Spanish text on the supported disc. Choose **Apply** to switch without restarting. Enable **Subtitles** on the same page for dialogue captions. Mouse, keyboard, and controller navigation are supported. The added PC settings labels remain in English; this is a text-language option, not a separate voice-language option.
- **Update cleanup:** after successful preparation, setup removes superseded installer-owned game-data generations. Updating the existing folder preserves saves, settings, original ISO/title update, and unknown user files.

## Downloads and installation

| Package | Use |
| --- | --- |
| **Condemned2-BloodierEdition-0.2-Windows.zip** | Windows launcher, runtime, and setup tools. |
| **Condemned2-BloodierEdition-0.2-Linux-experimental.tar.gz** | Experimental native Linux launcher and runtime. |
| **Condemned2-BloodierEdition-0.2-Source.zip** | Project source, patched SDK, build instructions, and tests. |

**SHA256SUMS.txt** lists the archive checksums. The source ZIP is for development and is not a playable installation.

For a first installation, extract the complete platform package into a new, empty, writable folder. Supply your supported Xbox 360 ISO and matching title update in **assets**, or select their existing locations. Start **Condemned 2 Bloodier Edition.exe** on Windows or **`./BloodierEdition.sh`** on Linux, then choose **Prepare game**. Setup includes shader and game-code preparation. See the [installation guide](INSTALL.md) for platform requirements.

### Updating from 0.1

Quit the game and close the launcher. Back up **game/hdd/** and **game/settings.toml** on Windows, or **hdd/** and **settings.toml** at the Linux package root. Extract the matching platform archive's **contents over your existing installation**, replacing package files. Do not put its versioned top folder inside the existing installation. On Linux, preserve executable permissions.

Leave your existing **assets**, installation state, saves, and settings in place, then open the updated launcher and choose **Prepare game**. Preparation needs temporary space for the new data; after verification and activation, setup removes superseded installer-owned game-data folders. Unknown files are left alone. You do not need a second full installation or a save transfer for this update.

If a package file could not be replaced, close both applications and extract the package again. If preparation fails, correct the error and choose **Try again**. Manual package replacement is not automatically rolled back. Follow the [full upgrade steps](INSTALL.md#upgrading-to-02). Your existing brightness setting is retained; review it after the gamma correction. **Check for updates** still opens the release page and does not download or install updates automatically.

## Verification and remaining limits

The corrected gamma table was verified in a running Windows game: the renderer's RGB table matched the native display-converted table and was not an identity curve. Focused Windows tests also checked the production gamma shader, single application, channel handling, alpha preservation, inline-prompt sizing, and input-device transitions.

The native Linux runtime includes the same changes and rebuilt successfully. Focused native gamma and SDL input checks passed. These checks do **not** establish Linux GPU presentation, physical-controller, Steam Deck, audio, or suspend/resume acceptance.

The gamma fix has not been calibrated against an original Xbox 360 and display capture. No complete campaign playthrough or broad GPU/controller coverage is claimed. Multiplayer remains unsupported, and [ultrawide modes](INSTALL.md#experimental-ultrawide) remain experimental with the limits documented in 0.1. Hardware-specific graphics pipelines may still be created on first use.

## Package contents and credits

The player packages contain the launcher, runtime, setup tools, and approved presentation artwork, fonts, and icons. They exclude the ISO, title update, playable game data, prebuilt guest-code DLL/SO, saves, personal settings, recorded logs, captures, crash dumps, and debug symbols. The source ZIP retains development tests and verification tools. Setup uses the original game files you provide.

Built with **[Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp)** by **[TGP482](https://github.com/TGP482)**. Credit to Monolith Productions and SEGA for the original game, and to the SDK and dependency contributors. New project code uses the [MIT License](../LICENSE); original presentation assets and third-party components retain their respective rights and licenses. See the [full credits](../README.md#credits-and-licensing).

Gamma research credit goes to **Xenia, Triang3l, and contributors** for [HDTV output gamma and lookup-table handling](https://github.com/xenia-project/xenia/commit/ea9ee0d4ba2c586450c7e36b37424c4dffb147ec), **FusionFix, ThirteenAG, and contributors** for the [ConsoleGamma reference](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix/blob/e0590eb67f93e6558df3bac004cca348466d3025/source/resources/gamma/ConsoleGamma.fx), and **Crytek / CRYENGINE documentation** for the [Xbox 360 display-transform explanation](https://www.cryengine.com/docs/static/engines/cryengine-3/categories/1638401/pages/1605651). Bloodier Edition uses Condemned 2's native display-converted lookup table; these references informed the correction without importing their gamma implementations.

Report problems with the release version, operating system, GPU, input device, chapter/checkpoint, and reproduction steps in an [issue](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues). Use the launcher's opt-in [Diagnostic run](INSTALL.md#diagnostic-runs) when troubleshooting information is requested. Do not attach copyrighted game files.
