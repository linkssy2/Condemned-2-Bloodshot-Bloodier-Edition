# Condemned 2 Bloodshot: Bloodier Edition

An unofficial native PC recompilation of **Condemned 2: Bloodshot**, built with [Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp). Bloodier Edition brings mouse and keyboard controls, PC settings, and a portable launcher to the original game.

**[Downloads](#downloads)** · **[Installation](docs/INSTALL.md)** · **[Controls](CONTROLS.md)** · **[0.4.2 release notes](docs/RELEASE_NOTES_0.4.2.md)** · **[Report a bug](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues)**

![Bloodier Edition launcher with the game's menu artwork and integrated edition title](docs/images/launcher.png)

> [!IMPORTANT]
> **Version 0.4.2 is an early build. Expect bugs.** Selected scenes and features have been tested; a complete campaign playthrough and broad hardware testing are still outstanding. Back up your saves before trying a new build. HDR, native Linux and ultrawide support are experimental; Steam Deck has not been verified on hardware.

## New in 0.4.2

Installation from complete extracted disc folders alongside ISO installation; further HDR bright-edge corrections; the Vulkan sleeve-flicker fix; RecompLauncher integration; optional **Flashlight shadows**, off by default; repeated-input prompt and audio-routing corrections. See the [0.4.2 release notes](docs/RELEASE_NOTES_0.4.2.md). The language and menu improvements from [0.4.1](docs/RELEASE_NOTES_0.4.1.md) remain included.

> [!IMPORTANT]
> **Updating to 0.4.2 requires a manual package update.** The updater shipped with public 0.4.1 rejects the new `recomplauncher.json` file before replacing anything. Follow the [same-folder upgrade steps](docs/INSTALL.md#upgrading-to-042) to keep installed game data, saves and settings.

## Included from 0.3

- **RexLiveless Guide:** an Xbox 360-style Guide connects account, profile and online-service pages to the existing PC runtime. Xbox Live and Instant Action become available only while an online account is signed in and connected; offline profiles and saves keep their existing identity.
- **Player Match matchmaking:** two Windows game instances found and joined a match through Instant Action, shared their Ready state and entered Burnback Alley gameplay against a local mock directory. Internet play, production services, ranked matches and voice chat remain unverified.
- **Ragdoll Changes toggle:** **Graphics > Quality > Ragdoll Changes** enables or disables the added ragdoll behavior. It defaults to **On** and is saved with your settings.
- **Ambience loops:** corrected playback of whole-buffer loops so pending decoded samples finish before the sound repeats. The existing FFmpeg decoder remains in use.
- **Faster runtime-update preparation:** setup verifies and reuses installed game data, then rebuilds shaders and game code. Unchanged game data does not need to be extracted again.
- **Verified game-code preparation:** generated compiler files are checked against their expected contents before compilation. Changed or inconsistent files are replaced through verified fresh copies; write failures are reported instead of silently accepted.
- **Investigation and dialogue prompts:** the SCU dialogue screen now shows mouse/keyboard Select and Scroll prompts. Notebook replacement choices, response and activation prompts, inline tutorials, magnet-crane movement, and Challenge Begin/Restart/Quit prompts also receive corrections.
- **PlayStation and Nintendo Switch prompts:** new textured button artwork follows the original Xbox 360 style across supported menus, tutorials, investigations, camera and GPS prompts. The active supported controller selects its prompt family; using mouse or keyboard restores the bound PC prompts.
- **Controller detection:** supported PS3/PS4/PS5 and Switch Pro/Joy-Con devices use their corresponding symbols after controller input. Unknown controllers and remappers exposing an Xbox controller retain Xbox prompts. Button positions stay consistent; Switch labels follow Nintendo's layout.
- **Investigation input:** notebook replacement choices follow their native selection route, and opening a native menu releases investigation input.
- **Offline menu access for testing:** Bloodshot Fight Club and **Multiplayer > System Link** can be opened, retaining native locked-content rules. Their Select, Back, Refresh and Match Settings actions use the shared active-device prompts. Native System Link networking and gameplay remain unverified.

The [0.2.1 changes](docs/RELEASE_NOTES_0.2.1.md), including launcher update installation, optional ambient occlusion (now FidelityFX CACAO), experimental HDR and hidden cursors during FMVs, remain included. AO and HDR still default to **Off**. The earlier gamma, Spanish text/subtitle and installation-cleanup fixes are retained. See the [0.3 release notes](docs/RELEASE_NOTES_0.3.md) for validation limits and follow the [upgrade instructions](docs/INSTALL.md#upgrading-to-03) for an existing installation.

## What Bloodier Edition adds

- **Mouse and keyboard gameplay:** raw mouse look, primary and alternate key bindings, keyboard prompts, and a dedicated gun-melee action.
- **Controller-aware prompts:** Xbox, PlayStation and Nintendo Switch artwork follows the active detected controller across supported interfaces. Steam Input or other remappers that present an Xbox device use Xbox prompts.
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
| **Condemned2-BloodierEdition-0.4.2-Windows.zip** | Windows launcher, runtime, and bundled setup tools. |
| **Condemned2-BloodierEdition-0.4.2-Linux-experimental.tar.gz** | Experimental native Linux launcher and runtime. |
| **Condemned2-BloodierEdition-0.4.2-Source.zip** | Project source, the patched SDK, build instructions, and tests. For development. |

The release includes **SHA256SUMS.txt** for checking downloads. The source ZIP is not a playable installation.

## Getting started

The steps below are for a **first installation**. To update an existing installation to 0.4.2, close the game and launcher, back up saves/settings, and merge the matching platform package's **contents into the same folder**, replacing matching package files. Keep **assets**, installation state, saves and settings; do not nest the archive's versioned folder or delete the existing installation. Open the updated launcher and choose **Prepare game**. See the [full upgrade steps](docs/INSTALL.md#upgrading-to-042).

### Windows

1. Download the **Windows release ZIP**, then extract the whole folder into a **new, empty, writable folder**.
2. Supply your own supported Xbox 360 ISO or [complete extracted disc folder](docs/INSTALL.md#using-an-extracted-disc-folder), plus the matching title update. Put them in **assets**, or use **Choose ISO** / **Choose game folder** and the title-update chooser.
3. Open **Condemned 2 Bloodier Edition.exe** and choose **Prepare game**.
4. Once preparation finishes, choose **Play**. **Condemned2.exe** can also start the prepared game directly.

### Native Linux — experimental

1. Download the **Linux experimental `.tar.gz`** and extract it **on Linux** into a new writable folder on a native Linux filesystem, such as ext4. This preserves the bundled tools' executable permissions.
2. Create an **assets** folder if needed. Supply your supported ISO or [complete extracted disc folder](docs/INSTALL.md#using-an-extracted-disc-folder), plus the matching title update, through **assets** or the launcher's source choosers.
3. Open a terminal in the extracted folder and run **`./BloodierEdition.sh`**.
4. Choose **Prepare game**, wait for setup and shader preparation, then choose **Play**. Python and compilation tools are bundled.

See the [Linux requirements and install guide](docs/INSTALL.md#experimental-native-linux). **Steam Deck:** use Desktop Mode for setup and leave forced Proton compatibility disabled. Device testing is still outstanding; [Deck setup details](linux/README.md#portable-setup) are provided for experimental testing.

See [installation and save-transfer instructions](docs/INSTALL.md) before moving an existing installation.

For a clean installation, bring your original ISO or complete extracted disc folder, plus the matching title update. Leave old prepared data and installation metadata behind; transfer saves separately after setup. Folder imports are verified and copied into **assets/.installed** without changing the originals. Runtime updates reuse that managed copy even if the original folder is no longer available.

The package includes presentation artwork, fonts, and icons. It does **not** include the ISO, title update, playable game data, or a prebuilt guest-code DLL/SO. Preparation uses the game files you provide.

## Platforms

| Platform | Status |
| --- | --- |
| Windows 10/11 x64 | Primary 0.4.2 release target; Direct3D 12 |
| Native Linux x86-64 | Experimental 0.4.2 build; separate native package |
| Steam Deck | Not yet validated on the device |

The Linux build uses SDL, FAudio, and Vulkan through native vkd3d, without Wine or Proton. Version 0.3 includes the Guide, ragdoll setting, investigation prompts and controller families alongside the launcher updater, AO/HDR settings and earlier fixes. Native builds and focused component checks passed, including the local matchmaking fixture. Actual Linux multiplayer, physical-controller acceptance of the new prompts, and HDR output on a native Linux display remain unverified. Earlier Linux builds reached menus and gameplay under WSLg. Broader Linux and Steam Deck testing is still needed for presentation, performance, controls, audio, and suspend/resume behavior. Read the [Linux status and requirements](linux/README.md).

## Reporting a problem

Open an [issue](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues) with the release version, Windows/Linux version, GPU, input device, chapter or checkpoint, and steps to reproduce it. A short recording helps with visual or audio problems. If logs or a frame capture are needed, follow the [diagnostic-run instructions](docs/INSTALL.md#diagnostic-runs). Check logs for personal paths before sharing them; do not upload disc images, title updates, or extracted game files.

Want to work on the project? See [building from source](docs/BUILDING.md).

## Credits and licensing

- **[TGP482](https://github.com/TGP482)** — creator of **[Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp)**, the recompilation framework this project builds upon.
- **Monolith Productions and SEGA** — the original game and its artwork, music, fonts, and other assets.
- **AMD and Intel — [FidelityFX CACAO](https://github.com/GPUOpen-Effects/FidelityFX-CACAO)** — the current ambient-occlusion implementation, under its [MIT License](src/common/shaders/cacao/LICENSE). The project owner tested the new effects on all three Windows APIs.
- **Intel and the [XeGTAO contributors](https://github.com/GameTechDev/XeGTAO)** — the ambient-occlusion implementation used through version 0.3.1, under the [MIT License](src/common/shaders/xegtao/LICENSE).
- **[Xenia Edge](https://github.com/has207/xenia-edge), heel, [has207/FFmpeg](https://github.com/has207/FFmpeg), and contributors** — XMA frame-decoder and loop-timing research used to compare identical Condemned 2 sounds and verify the ambience-loop correction. The production decoder remains FFmpeg; this does not import Edge's renderer or emulator.
- **[masterspike52/RexLiveless](https://github.com/masterspike52/RexLiveless), [SolarCookies/RexLiveless](https://github.com/SolarCookies/RexLiveless), and their contributors** — the Guide and replacement online-service client adapted to Bloodier Edition's existing runtime and UI. Included since 0.3; see its [provenance and licensing status](docs/REXLIVELESS_PROVENANCE.md).
- The contributors to the SDK and its dependencies — see the [SDK third-party notices](sdk/THIRD_PARTY.txt) and the notices shipped in **support/licenses**.

The 0.2 gamma correction was informed by these research references:

- **Xenia, Triang3l, and contributors** — [Xbox 360 HDTV output gamma and lookup-table handling](https://github.com/xenia-project/xenia/commit/ea9ee0d4ba2c586450c7e36b37424c4dffb147ec).
- **FusionFix, ThirteenAG, and contributors** — the [ConsoleGamma shader reference](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix/blob/e0590eb67f93e6558df3bac004cca348466d3025/source/resources/gamma/ConsoleGamma.fx).
- **Crytek / CRYENGINE documentation** — the [Xbox 360 display-transform explanation in Console Specific Notes](https://www.cryengine.com/docs/static/engines/cryengine-3/categories/1638401/pages/1605651).

Bloodier Edition applies Condemned 2's own native display-converted lookup table. These references informed the correction; their gamma implementations were not imported into this project.

Exact audio research revisions and integration attribution are recorded in [the upcoming integration credits](docs/INTEGRATION_CREDITS.md).

New Bloodier Edition project code is available under the [MIT License](LICENSE). Existing SDK and third-party components retain their own licenses. Game artwork, fonts, icons, and other original assets are **not** covered by this project's MIT license; rights remain with their respective owners. See [presentation-asset credits](launcher/assets/CREDITS.md).

This is an unofficial project and is not affiliated with or endorsed by Monolith Productions, SEGA, or Microsoft.
