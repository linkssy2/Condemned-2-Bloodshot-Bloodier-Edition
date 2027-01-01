# Condemned 2 Bloodshot: Bloodier Edition

An unofficial native PC recompilation of **Condemned 2: Bloodshot**, built with [Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp). Bloodier Edition brings mouse and keyboard controls, PC settings, and a portable launcher to the original game.

**[Downloads](#downloads)** · **[Installation](docs/INSTALL.md)** · **[Controls](CONTROLS.md)** · **[0.5.3 release notes](docs/RELEASE_NOTES_0.5.3.md)** · **[Report a bug](https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/issues)**

![Bloodier Edition launcher with the game's menu artwork and integrated edition title](docs/images/launcher.png)

> [!IMPORTANT]
> **Version 0.5.3 is an early build. Expect bugs.** Selected scenes and features have been tested; a complete campaign playthrough and broad hardware testing are still outstanding. Back up your saves before trying a new build. HDR, native Linux and ultrawide support are experimental; Steam Deck has not been verified on hardware.

## New in 0.5.3

Standalone updates now check GitHub and GitLab. RecompLauncher handles managed updates and identifies which input needs replacing if setup fails. The Windows ZIP is about 9.7 MB smaller. After setup, use the new C# shortcut **Condemned2.exe** to play directly. The native Linux runtime is unchanged. See [how to upgrade](docs/INSTALL.md#upgrading-to-053).

## Included from 0.5.1

On Linux, choose **Install location → Browse…** to use a mounted microSD card, another drive or an existing installation. The standalone AppImage remembers the folder for both **Play** and `--play`. Switching folders leaves your old installation and saves in place. See [Linux install location](docs/INSTALL.md#linux-install-location).

## Included from 0.5.0

The launcher supports RecompLauncher setup, switches from the cover to the original menu artwork when your game files are available, and can install an optional Russian text pack. Both Windows shortcuts now start RexLiveless the same way as Play.

PlayStation prompts now use the Options and Create symbols. Tutorial diagrams and trigger labels match PlayStation and Nintendo controllers. The opening brick hit no longer flashes back to gameplay during the whiteout.

In **Options → Graphics**, find **Skip intro** under **Cinematics** and **Pause on focus loss** under **Display**. Moving across menu items should also feel smoother.

## Included from 0.4.9

The Windows launcher recognizes verified Wine mount points above the game folder and can read your ISO when Wine or Proton returns Windows error 120. If the old launcher rejects your installation path, apply the ZIP manually and choose **Prepare game**.

## Included from 0.4.8

Direct3D 12 now starts with smaller upload buffers and grows them as needed. A dedicated worker can build graphics pipelines while shader compilation is busy. The audio mixer can reduce extra buffering after playback stabilizes. It also limits loud peaks when multiple combat sounds play at once.

Reduced the repeating checkerboard pattern around bright lights at higher render resolutions. The fix smooths the glow while keeping the original bloom intensity and exposure settings. It applies automatically in campaign and multiplayer. Native resolution is unchanged.

## Included from 0.4.7

Fixed a campaign audio issue that could silence music and sound effects after repeated checkpoint retries. The game now reuses sound banks that are already loaded, leaving room for sounds in later scenes.

## Included from 0.4.6

**Mouse wheel walk speed (campaign)** is off by default. Enable it in **Options → Controls** and choose **Apply**. Scroll down to slow your keyboard movement or up to return to normal speed. Hold **Ctrl** to walk at the slowest pace or **Shift** to sprint. Release the key to resume your selected pace.

There are six speeds. The game saves the toggle and starts each session at normal speed. Controller movement, Fight Club and multiplayer are unchanged.

## Included from 0.4.5

Use one **Play** button for campaign and multiplayer. On Windows, select **Multiplayer** and press **Home** or **F10** to sign in to RexLiveless for friends, messages, game invites, achievement sync and leaderboards. The community relay handles matchmaking and gameplay. Choose **Xbox LIVE → Player Match** to host or join. To invite a friend, use the same community room and leave a public slot open. Leaving multiplayer restores the local profile and campaign settings. Read the [multiplayer guide](multiplayer/README.md) for account, privacy and connection details.

The achievement notification includes an animated badge and chime on both platforms. Linux retains its existing multiplayer implementation.

## Included from 0.3

- **RexLiveless Guide:** an Xbox 360-style Guide connects account, profile and online-service pages to the existing PC runtime. Xbox Live and Instant Action become available only while an online account is signed in and connected; offline profiles and saves keep their existing identity.
- **Player Match matchmaking:** two Windows game instances found and joined a match through Instant Action, shared their Ready state and entered Burnback Alley gameplay against a local mock directory. Windows 0.4.5 also passed two-client Custom Match and Quick Match tests through the public relay. Ranked play and voice chat remain unverified.
- **Ragdoll Changes toggle:** **Graphics > Quality > Ragdoll Changes** enables or disables the added ragdoll behavior. It defaults to **On** and is saved with your settings.
- **Ambience loops:** corrected playback of whole-buffer loops so pending decoded samples finish before the sound repeats. The existing FFmpeg decoder remains in use.
- **Faster runtime-update preparation:** setup verifies and reuses installed game data, then rebuilds shaders and game code. Unchanged game data does not need to be extracted again.
- **Verified game-code preparation:** generated compiler files are checked against their expected contents before compilation. Changed or inconsistent files are replaced through verified fresh copies; write failures are reported instead of silently accepted.
- **Investigation and dialogue prompts:** the SCU dialogue screen now shows mouse/keyboard Select and Scroll prompts. Notebook replacement choices, response and activation prompts, inline tutorials, magnet-crane movement, and Challenge Begin/Restart/Quit prompts also receive corrections.
- **PlayStation and Nintendo Switch prompts:** new textured button artwork follows the original Xbox 360 style across supported menus, tutorials, investigations, camera and GPS prompts. The active supported controller selects its prompt family; using mouse or keyboard restores the bound PC prompts.
- **Controller detection:** supported PS3/PS4/PS5 and Switch Pro/Joy-Con devices use their corresponding symbols after controller input. Unknown controllers and remappers exposing an Xbox controller retain Xbox prompts. Button positions stay consistent; Switch labels follow Nintendo's layout.
- **Investigation input:** notebook replacement choices follow their native selection route, and opening a native menu releases investigation input.
- **Offline menu access for testing:** Bloodshot Fight Club and **Multiplayer > System Link** can be opened, retaining native locked-content rules. Their Select, Back, Refresh and Match Settings actions use the shared active-device prompts. Two Windows clients have played System Link together on the same PC.

The [0.2.1 changes](docs/RELEASE_NOTES_0.2.1.md), including launcher update installation, optional ambient occlusion (now FidelityFX CACAO), experimental HDR and hidden cursors during FMVs, remain included. AO and HDR still default to **Off**. The earlier gamma, Spanish text/subtitle and installation-cleanup fixes are retained. See the [0.3 release notes](docs/RELEASE_NOTES_0.3.md) for validation limits and follow the [upgrade instructions](docs/INSTALL.md#upgrading-to-03) for an existing installation.

## What Bloodier Edition adds

- **Mouse and keyboard gameplay:** raw mouse look, primary and alternate key bindings, keyboard prompts, and a dedicated gun-melee action.
- **Controller-aware prompts:** Xbox, PlayStation and Nintendo Switch artwork follows the active detected controller across supported interfaces. Steam Input or other remappers that present an Xbox device use Xbox prompts.
- **Clickable menus:** mouse selection, arrows, sliders, and draggable scrollbars in supported menus, including pause information and Extras. The new in-game settings also support keyboard and controller navigation.
- **Investigation controls:** hold right mouse to examine, use W/S to choose and E to accept, and use A/D for stacked choices. Hold R and move the mouse to select a forensic tool, with feedback using the original tool-wheel arrows.
- **PC graphics settings:** display mode and resolution, frame-rate controls, render scale, filtering and anti-aliasing, brightness, motion blur, film grain, optional ambient occlusion, and experimental HDR.
- **Camera and HUD options:** world and weapon field-of-view adjustment, a status-HUD toggle, and cinematic framing controls. Original 16:9 remains the default; [experimental ultrawide modes](docs/INSTALL.md#experimental-ultrawide) add Match display, 21:9, and 32:9 choices.
- **Portable setup and saves:** an animated launcher handles the title update, shader preparation, and game-code preparation. A direct game executable, quick-save/load bindings, and checkpoint history are included. **Check for updates** offers **Install update** for newer compatible GitHub or GitLab releases. Nothing is installed until you choose it.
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

Open the releases page on [GitHub](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases) or [GitLab](https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/releases) and choose the package for your platform:

| Package | Use |
| --- | --- |
| **Condemned2-BloodierEdition-0.5.3-Windows.zip** | Windows launcher, runtime, and bundled setup tools. |
| **Condemned2-BloodierEdition-0.5.3-Linux-x86_64.AppImage** | Experimental native Linux launcher and runtime. |
| **Condemned2-Russian.zip** | Optional Russian text, menus and subtitles for both platforms. Install through the launcher. |
| **Condemned2-BloodierEdition-0.5.3-Source.zip** | Project source, the patched SDK, build instructions, and tests. For development. |

The package set includes **SHA256SUMS.txt** for checking downloads. The source ZIP is not a playable installation. The releases page lists published builds; locally prepared packages are not offered by **Check for updates**.

## Getting started

From 0.5.2, choose **Check for updates** and then **Install update** on Windows or **View release** on Linux. If the release is missing on GitLab or you have 0.5.1 or earlier, download 0.5.3 manually from either host.

For a local Windows upgrade, back up your saves and settings. Close the game and launcher, then merge the contents of the ZIP’s top-level folder into your existing installation and choose **Prepare game**. On Linux, [replace the AppImage](docs/INSTALL.md#upgrading-to-053) and keep the same data folder.

### Windows

1. Download the **Windows release ZIP**, then extract the whole folder into a **new, empty, writable folder**.
2. Supply your own supported Xbox 360 ISO or [complete extracted disc folder](docs/INSTALL.md#using-an-extracted-disc-folder), plus the matching title update. Put them in **assets**, or use **Choose ISO** / **Choose game folder** and the title-update chooser.
3. Open **Condemned 2 Bloodier Edition.exe** and choose **Prepare game**.
4. Once preparation finishes, choose **Play**. **Condemned2.exe** can also start the prepared game directly.

### Native Linux — experimental

1. Download the Linux x86-64 AppImage, allow execution in the file properties and run it.
2. Choose **Install location** to change where the game is stored, then select your Xbox 360 ISO or complete extracted disc folder and the matching title update.
3. Choose **Prepare game**, then **Play**. For an existing 0.4.9 installation, follow the [migration instructions](docs/INSTALL.md#upgrading-to-050) before launching.

See the [Linux requirements and install guide](docs/INSTALL.md#experimental-native-linux). **Steam Deck:** use Desktop Mode for setup and leave forced Proton compatibility disabled. Device testing is still outstanding; [Deck setup details](linux/README.md#portable-setup) are provided for experimental testing.

See [installation and save-transfer instructions](docs/INSTALL.md) before moving an existing installation.

For a clean installation, bring your original ISO or complete extracted disc folder, plus the matching title update. Leave old prepared data and installation metadata behind; transfer saves separately after setup. Folder imports are verified and copied into **assets/.installed** without changing the originals. Runtime updates reuse that managed copy even if the original folder is no longer available.

The package includes presentation artwork, fonts, and icons. It does **not** include the ISO, title update, playable game data, or a prebuilt guest-code DLL/SO. Preparation uses the game files you provide.

## Platforms

| Platform | Status |
| --- | --- |
| Windows 10/11 x64 | Primary 0.5.3 target; Direct3D 12 default, Direct3D 11 and Vulkan options |
| Native Linux x86-64 | Experimental 0.5.3 build; separate native package |
| Steam Deck | Not yet validated on the device |

The native Linux build uses SDL, FAudio and Vulkan through vkd3d. In a Preston Hotel test under WSL, the flashlight shadow setting worked at 720p on Mesa 25.2.8 software Vulkan. Mesa 23.2.1 showed a translucent hand and bright sleeve. Hardware Vulkan gameplay, Linux multiplayer, HDR, physical controllers and Steam Deck support remain unverified. Read the [Linux status and requirements](linux/README.md).

## Reporting a problem

Open an [issue](https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/issues) with the release version, Windows/Linux version, GPU, input device, chapter or checkpoint, and steps to reproduce it. A short recording helps with visual or audio problems. If logs or a frame capture are needed, follow the [diagnostic-run instructions](docs/INSTALL.md#diagnostic-runs). Check logs for personal paths before sharing them; do not upload disc images, title updates, or extracted game files.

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
