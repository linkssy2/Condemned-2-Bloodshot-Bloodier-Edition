# Condemned 2 Bloodshot: Bloodier Edition

An unofficial native PC recompilation of **Condemned 2: Bloodshot**, built with [Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp). Bloodier Edition brings mouse and keyboard controls, PC settings, and a portable launcher to the original game.

**[Downloads](#downloads)** · **[Installation](docs/INSTALL.md)** · **[Controls](CONTROLS.md)** · **[0.2.1 release notes](docs/RELEASE_NOTES_0.2.1.md)** · **[Report a bug](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues)**

![Bloodier Edition launcher with the game's menu artwork and integrated edition title](docs/images/launcher.png)

> [!IMPORTANT]
> **Version 0.2.1 is an early build. Expect bugs.** Selected scenes and features have been tested; a complete campaign playthrough and broad hardware testing are still outstanding. Back up your saves before trying a new build. HDR, native Linux and ultrawide support are experimental; Steam Deck has not been verified on hardware.

## New in 0.2.1

- **Install updates from the launcher:** after **Check for updates** finds a newer compatible package, **Install update** downloads and verifies it, restarts the launcher, and prepares the updated game in the same folder. Saves, settings and original source files remain in place. Launchers from 0.1 and 0.2 need one manual upgrade to receive this feature.
- **Optional ambient occlusion:** **Graphics > Quality > Ambient occlusion** offers Off, Low, Medium and High using XeGTAO. It adds shading where surfaces meet and in corners, defaults to **Off**, and applies without restarting.
- **HDR prototype:** **Graphics > Display > HDR** defaults to **Off**. Compatible HDR displays gain adjustable peak brightness and paper white, with a 15-second Keep/Revert preview and SDR fallback. Windows HDR must be enabled first; native Linux HDR output remains unverified on hardware.
- **Cursor-free FMVs:** fullscreen videos hide the mouse cursor, including during mouse movement. Normal menu/controller cursor behavior returns when playback ends.

The [0.2 changes](docs/RELEASE_NOTES_0.2.md), including native Xbox 360 display gamma, prompt spacing, controller-menu cursor handling, live Spanish text/subtitle switching and old installation cleanup, are retained. See the [0.2.1 release notes](docs/RELEASE_NOTES_0.2.1.md) for validation limits and follow the [upgrade instructions](docs/INSTALL.md#upgrading-to-021) for an existing installation.

## What Bloodier Edition adds

- **Mouse and keyboard gameplay:** raw mouse look, primary and alternate key bindings, keyboard prompts, and a dedicated gun-melee action.
- **Clickable menus:** mouse selection, arrows, sliders, and draggable scrollbars in supported menus, including pause information and Extras. The new in-game settings also support keyboard and controller navigation.
- **Investigation controls:** hold right mouse to examine, use W/S to choose and E to accept, and use A/D for stacked choices. Hold R and move the mouse to select a forensic tool, with feedback using the original tool-wheel arrows.
- **PC graphics settings:** display mode and resolution, frame-rate controls, render scale, filtering and anti-aliasing, brightness, motion blur, film grain, optional ambient occlusion, and experimental HDR.
- **Camera and HUD options:** world and weapon field-of-view adjustment, a status-HUD toggle, and cinematic framing controls. Original 16:9 remains the default; [experimental ultrawide modes](docs/INSTALL.md#experimental-ultrawide) add Match display, 21:9, and 32:9 choices.
- **Portable setup and saves:** an animated launcher handles the title update, shader preparation, and game-code preparation. A direct game executable, quick-save/load bindings, and checkpoint history are included. **Check for updates** offers **Install update** for newer compatible GitHub releases; nothing is installed until you choose it.
- **Optional diagnostics:** normal play leaves troubleshooting capture off. Enable **Diagnostic run** in the launcher when collecting a bug report.
- **Gameplay and presentation fixes:** investigation prompts, camera/GPS tool controls, corpse dragging, video playback, menu focus, and input-release handling have received attention.

<table>
<tr>
<td width="50%"><img src="docs/images/pc-controls.png" alt="Rebindable PC controls integrated into the game's handheld menu"><br><em>PC settings within the original menu presentation.</em></td>
<td width="50%"><img src="docs/images/forensic-examination.png" alt="Forensic examination with E, W/S, A/D, and mouse prompts"><br><em>Mouse and keyboard prompts during an investigation.</em></td>
</tr>
</table>

*In-game development captures showing the PC controls and investigation interface.*

## Downloads

Open the [GitHub releases page](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases) and choose the package for your platform:

| Package | Use |
| --- | --- |
| **Condemned2-BloodierEdition-0.2.1-Windows.zip** | Windows launcher, runtime, and bundled setup tools. |
| **Condemned2-BloodierEdition-0.2.1-Linux-experimental.tar.gz** | Experimental native Linux launcher and runtime. |
| **Condemned2-BloodierEdition-0.2.1-Source.zip** | Project source, the patched SDK, build instructions, and tests. For development. |

The release includes **SHA256SUMS.txt** for checking downloads. The source ZIP is not a playable installation.

## Getting started

The steps below are for a **first installation**. To upgrade from 0.1 or 0.2, close the game and launcher, back up saves/settings, and replace the files in that same folder with the matching platform package's contents. Then choose **Prepare game**. Do not place the archive's versioned top folder inside your existing installation. Future compatible releases can use the new **Install update** button. Temporary space is needed during preparation; superseded installer-owned game data is removed after success. See the [full upgrade steps](docs/INSTALL.md#upgrading-to-021).

### Windows

1. Download the **Windows release ZIP**, then extract the whole folder into a **new, empty, writable folder**.
2. Put your own supported Xbox 360 disc image and matching title update in **assets**, or select them in the launcher.
3. Open **Condemned 2 Bloodier Edition.exe** and choose **Prepare game**.
4. Once preparation finishes, choose **Play**. **Condemned2.exe** can also start the prepared game directly.

### Native Linux — experimental

1. Download the **Linux experimental `.tar.gz`** and extract it **on Linux** into a new writable folder on a native Linux filesystem, such as ext4. This preserves the bundled tools' executable permissions.
2. Create an **assets** folder if needed and put your supported ISO and title update there, or select them in the launcher.
3. Open a terminal in the extracted folder and run **`./BloodierEdition.sh`**.
4. Choose **Prepare game**, wait for setup and shader preparation, then choose **Play**. Python and compilation tools are bundled.

See the [Linux requirements and install guide](docs/INSTALL.md#experimental-native-linux). **Steam Deck:** use Desktop Mode for setup and leave forced Proton compatibility disabled. Device testing is still outstanding; [Deck setup details](linux/README.md#portable-setup) are provided for experimental testing.

See [installation and save-transfer instructions](docs/INSTALL.md) before moving an existing installation.

For a clean installation, bring only your original ISO and title update. Leave old prepared data and installation metadata behind; transfer saves separately after setup.

The package includes presentation artwork, fonts, and icons. It does **not** include the ISO, title update, playable game data, or a prebuilt guest-code DLL/SO. Preparation uses the game files you provide.

## Platforms

| Platform | Status |
| --- | --- |
| Windows 10/11 x64 | Primary 0.2.1 release target; Direct3D 12 |
| Native Linux x86-64 | Experimental 0.2.1 build; separate native package |
| Steam Deck | Not yet validated on the device |

The Linux build uses SDL, FAudio, and Vulkan through native vkd3d, without Wine or Proton. Version 0.2.1 includes the launcher updater, AO/HDR settings and FMV cursor changes alongside the retained 0.2 fixes. Native builds and focused component checks passed; HDR output on a native Linux display remains unverified. Earlier Linux builds reached menus and gameplay under WSLg. Broader Linux and Steam Deck testing is still needed for presentation, performance, controls, audio, and suspend/resume behavior. Read the [Linux status and requirements](linux/README.md).

## Reporting a problem

Open an [issue](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues) with the release version, Windows/Linux version, GPU, input device, chapter or checkpoint, and steps to reproduce it. A short recording helps with visual or audio problems. If logs or a frame capture are needed, follow the [diagnostic-run instructions](docs/INSTALL.md#diagnostic-runs). Check logs for personal paths before sharing them; do not upload disc images, title updates, or extracted game files.

Want to work on the project? See [building from source](docs/BUILDING.md).

## Credits and licensing

- **[TGP482](https://github.com/TGP482)** — creator of **[Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp)**, the recompilation framework this project builds upon.
- **Monolith Productions and SEGA** — the original game and its artwork, music, fonts, and other assets.
- **Intel and the [XeGTAO contributors](https://github.com/GameTechDev/XeGTAO)** — the optional ambient-occlusion implementation, under the [MIT License](src/common/shaders/xegtao/LICENSE).
- The contributors to the SDK and its dependencies — see the [SDK third-party notices](sdk/THIRD_PARTY.txt) and the notices shipped in **support/licenses**.

The 0.2 gamma correction was informed by these research references:

- **Xenia, Triang3l, and contributors** — [Xbox 360 HDTV output gamma and lookup-table handling](https://github.com/xenia-project/xenia/commit/ea9ee0d4ba2c586450c7e36b37424c4dffb147ec).
- **FusionFix, ThirteenAG, and contributors** — the [ConsoleGamma shader reference](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix/blob/e0590eb67f93e6558df3bac004cca348466d3025/source/resources/gamma/ConsoleGamma.fx).
- **Crytek / CRYENGINE documentation** — the [Xbox 360 display-transform explanation in Console Specific Notes](https://www.cryengine.com/docs/static/engines/cryengine-3/categories/1638401/pages/1605651).

Bloodier Edition applies Condemned 2's own native display-converted lookup table. These references informed the correction; their gamma implementations were not imported into this project.

New Bloodier Edition project code is available under the [MIT License](LICENSE). Existing SDK and third-party components retain their own licenses. Game artwork, fonts, icons, and other original assets are **not** covered by this project's MIT license; rights remain with their respective owners. See [presentation-asset credits](launcher/assets/CREDITS.md).

This is an unofficial project and is not affiliated with or endorsed by Monolith Productions, SEGA, or Microsoft.
