# Bloodier Edition 0.2.1

[Project home](../README.md) · [Install and upgrade](INSTALL.md) · [Controls](../CONTROLS.md) · [0.2 release notes](RELEASE_NOTES_0.2.md)

**Version 0.2.1 — launcher update installation, optional ambient occlusion, an HDR prototype, and fullscreen-video cursor handling.** This is an early build. Native Linux, HDR and ultrawide support remain experimental; expect bugs and hardware differences.

## Changes since 0.2

- **Install updates from the launcher:** on Windows and native Linux, **Check for updates** can offer **Install update** for a newer compatible package. It downloads and verifies the archive, restarts the launcher, replaces package files, and prepares the updated game in the same folder. Saves, settings, original source files and unrelated files are preserved. Downloads can be cancelled before installation is handed off, and interrupted package replacement has recovery. Checking alone never installs anything. The launchers shipped in 0.1 and 0.2 need one manual upgrade to receive this feature.
- **Optional XeGTAO ambient occlusion:** **Options > Graphics > Quality > Ambient occlusion** offers **Off / Low / Medium / High**. It defaults to **Off** and applies without restarting. The effect adds shading where surfaces meet and in corners; it does not replace the original shadow system.
- **Experimental HDR:** **Options > Graphics > Display > HDR** defaults to **Off**, with **Peak brightness** and **Paper white** controls. Compatible output preserves available scene-highlight headroom, while menus and fullscreen videos retain their SDR reference brightness. Display changes use a **15-second Keep/Revert preview**, with capability checks and SDR fallback. Enable Windows HDR for your display before using it. See the [HDR setup and limits](INSTALL.md#experimental-hdr).
- **Fullscreen-video cursor:** the mouse cursor stays hidden during fullscreen videos, including startup, attract, Extras and gameplay playback, even when the mouse moves. Normal menu/controller cursor behavior returns afterward. Keyboard video-skip input and focus recovery are retained.

The [0.2 changes](RELEASE_NOTES_0.2.md) remain included: native Xbox 360 display gamma, inline-prompt spacing, controller-menu cursor handling, live Spanish text/subtitle switching, and superseded installation cleanup. HDR and AO remain off unless enabled; the normal SDR path retains the gamma correction.

## Downloads and installation

| Package | Use |
| --- | --- |
| **Condemned2-BloodierEdition-0.2.1-Windows.zip** | Windows launcher, runtime, and setup tools. |
| **Condemned2-BloodierEdition-0.2.1-Linux-experimental.tar.gz** | Experimental native Linux launcher and runtime. |
| **Condemned2-BloodierEdition-0.2.1-Source.zip** | Project source, patched SDK, build instructions, and tests. |

**SHA256SUMS.txt** lists the archive checksums. The source ZIP is for development and is not a playable installation.

For a first installation, extract the complete platform package into a new, empty, writable folder. Supply your supported Xbox 360 ISO and matching title update in **assets**, or select their existing locations. Start **Condemned 2 Bloodier Edition.exe** on Windows or **`./BloodierEdition.sh`** on Linux, then choose **Prepare game**. Setup includes shader and game-code preparation. See the [installation guide](INSTALL.md) for platform requirements.

### Upgrading from 0.1 or 0.2

**This upgrade is manual once:** the old launcher only opens the release page and cannot install 0.2.1 itself.

Quit the game and close the launcher. Back up **game/hdd/** and **game/settings.toml** on Windows, or **hdd/** and **settings.toml** at the Linux package root. Extract the matching platform archive's **contents over your existing installation**, replacing package files. Do not put the archive's versioned top folder inside the existing installation. On Linux, extract on Linux and preserve executable permissions.

Leave **assets**, installation state, saves and settings in place. Open the updated launcher and choose **Prepare game**. Preparation requires temporary space for new data; superseded installer-owned game-data folders are removed after successful verification and activation. Saves, settings, original ISO/title update and unknown user files are preserved. No second full installation or save transfer is required.

If extraction is interrupted, close the game and launcher and extract the complete package again. Correct preparation errors and use **Try again**; manual package replacement is not automatically rolled back. Follow the [full upgrade steps](INSTALL.md#upgrading-to-021). Later compatible releases can use the new launcher's **Install update** button.

## Verification and remaining limits

Windows AO and HDR were verified in selected Preston Hotel scenes on an RTX 3090, including HDR and High AO together, actual HDR highlight output, and display Keep/Revert transitions. Production shader readback checks also cover output math, SDR gamma preservation, and failure recovery. These checks are not physical display calibration or a complete campaign assessment.

Focused Windows and native Linux checks passed for the update downloader, package replacement and recovery, settings, input and cursor policy. Updater fixtures checked preservation of saves/settings and cancellation or interruption handling. FMV cursor behavior passed Windows input, native game-state and SDL checks; live playback across the full video library and physical Linux desktop cursor acceptance remain outstanding.

The native Linux runtime includes these changes and rebuilt successfully. Native presentation and capability checks ran under WSLg, whose display path did not offer the HDR format/color-space pair. **Positive HDR output on native Linux hardware, Steam Deck OLED and other compositors remains unverified.** Steam Deck performance, controls, audio and suspend/resume also need hardware testing.

HDR cannot recover highlights already clipped by the original rendering; scene-by-scene calibration is incomplete. AO is a screen-space effect and cannot account for all off-screen surfaces. No broad GPU/controller coverage or full campaign playthrough is claimed. Multiplayer remains unsupported, [ultrawide modes](INSTALL.md#experimental-ultrawide) remain experimental, and hardware-specific graphics pipelines may still be created on first use.

## Package contents and credits

Player packages contain the launcher, runtime, setup tools, and approved presentation artwork, fonts and icons. They exclude the ISO, title update, playable game data, prebuilt guest-code DLL/SO, saves, personal settings, recorded logs, captures, crash dumps and debug symbols. The source ZIP retains development tests and verification tools. Setup uses the original game files you provide.

Built with **[Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp)** by **[TGP482](https://github.com/TGP482)**. Credit to Monolith Productions and SEGA for the original game, and to the SDK and dependency contributors. **Intel and the [XeGTAO contributors](https://github.com/GameTechDev/XeGTAO)** provide the ambient-occlusion implementation under its [MIT License](../src/common/shaders/xegtao/LICENSE).

Gamma research credits remain with Xenia/Triang3l and contributors, FusionFix/ThirteenAG and contributors, and Crytek/CRYENGINE documentation. Bloodier Edition uses Condemned 2's native display-converted lookup table. See the [full credits and research references](../README.md#credits-and-licensing).

New project code uses the [MIT License](../LICENSE). Original presentation assets and third-party components retain their respective rights and licenses.

Report problems with the release version, operating system, GPU, input device, chapter/checkpoint and reproduction steps in an [issue](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues). Use the launcher's opt-in [Diagnostic run](INSTALL.md#diagnostic-runs) when troubleshooting information is requested. Do not attach copyrighted game files.
