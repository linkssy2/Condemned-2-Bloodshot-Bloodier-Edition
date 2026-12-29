# Installation and saves

[Project home](../README.md) · [Controls](../CONTROLS.md) · [Release notes](RELEASE_NOTES_0.5.1.md)

## Windows requirements

- Windows 10 or 11, 64-bit.
- An x86-64-v2-capable CPU and a Direct3D 12-capable graphics driver.
- .NET Framework 4.8.
- A writable folder and enough free space for your source files, extracted game data, and preparation files.
- Your own supported **Condemned 2: Bloodshot Xbox 360 ISO or complete extracted disc folder**, plus the **matching title update**.

Setup checks the exact supported inputs; not every disc revision or title update is interchangeable. See the [supported executable identity](BUILDING.md#game-inputs) and [title-update reference](../tools/title_update/README.md).

For a removable drive, use a filesystem that supports files larger than 4 GB, such as NTFS or exFAT. The release package carries its setup tools; you do not need to install Python or a compiler.

## First installation

1. Open the [releases page](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases) and download the Windows release ZIP. GitHub's automatically generated **Source code** archives are for development and are not the playable package.
2. Extract the entire ZIP into a **new, empty, writable folder**. Do not run it from inside the ZIP.
3. Supply your disc ISO or [complete extracted disc folder](#using-an-extracted-disc-folder), plus the matching title update. Put them in **assets**, or use **Choose ISO** / **Choose game folder** and the title-update chooser.
4. Run **Condemned 2 Bloodier Edition.exe**.
5. Choose **Prepare game**. Setup verifies the sources, extracts or copies the required files, applies the title update, prepares guest shaders, and builds the game code.
6. Wait for preparation to finish, then choose **Play**.

The launcher switches from the cover to the original menu artwork as soon as it can read the menu textures from your installed copy, ISO or extracted folder. You can add a source while the launcher is open. The artwork can appear before setup finishes. Use the **Play** button to tell when the game is ready.

For a clean install, do not copy an old **assets/.installed** folder or old **launcher** installation metadata into the new folder. Supply your original ISO or complete extracted disc folder and matching title update, or select those originals from their existing location. Transfer your saves separately after preparation using the instructions below.

Shader preparation is part of the launcher. There is no separate shader-preparation application to open. Graphics pipelines specific to your GPU, and combinations first encountered during gameplay, may still be created on first use.

After preparation, both **Condemned2.exe** and **game/Condemned2.exe** run the same installation checks and multiplayer setup as **Play**. Keep the entire package together. To sign in, select **Multiplayer**, then press **F10** or **Home**.

**Check for updates** contacts this project's GitHub releases page. When a newer compatible package is available with a verified download checksum, **Install update** downloads and verifies it, then restarts the launcher to replace package files and prepare the updated game. **View release** opens its release notes. Nothing is installed until you choose **Install update**; preparation and play do not require this optional check.

### Using an extracted disc folder

1. Extract your supported Xbox 360 ISO completely with your preferred disc-extraction tool. Keep the original filenames and directory structure, including **$systemupdate** and all expected disc-manifest files.
2. In the launcher, choose **Choose game folder** and select the disc root containing **default.xex** and `Layer*.Arch*` files. Do not select a parent folder, a patched executable, or an old prepared **assets/.installed** generation.
3. Supply the matching title update through its chooser or **assets**. The extracted folder does not replace the title update.
4. Choose **Prepare game**. Setup checks the supported files by size and hash, then copies them into its managed **assets/.installed** folder. Your original extraction stays unchanged. Keep it accessible until preparation finishes.

For automatic detection, place the extracted files directly under **assets**, or in one immediate child such as **assets/Disc**. That folder must contain **default.xex**. Automatic detection does not search deeper. When multiple possible disc sources are present, choose the intended ISO or folder explicitly.

Successful imports no longer depend on the original folder for normal play or runtime updates. The updater preserves the installed data and its source metadata, and preparation verifies and reuses that managed copy. Keep a backup of your original sources for a future clean install or to repair damaged installed files.

The setup backend also accepts **`--game-folder=/path/to/disc`** with **`--tu=/path/to/title-update`** for command-line preparation. **`--game-folder`** and **`--iso`** are mutually exclusive. Quote each complete argument when its path contains spaces; see the [headless entrypoints](RECOMPLAUNCHER.md#entrypoints-and-packaging).

## Russian text and subtitles

1. Prepare the game, close it and open the Bloodier Edition launcher. Scroll just below **Refresh files** and select **Russian / Русский**.
2. Choose **Download and install** when the matching pack is available on GitHub. For a preview or an offline install, choose **Install from local ZIP…** and select **Condemned2-Russian.zip** without unpacking it.
3. Start the game. The pack uses the Auto or English language slot. If another language is selected, choose **Options → Controls → Text language → Русский**. Enable **Subtitles** on the same page and apply the changes. In Russian, the path is **Настройки → Управление → Субтитры → Включено → Применить**.

The translation covers menus, prompts and dialogue subtitles. The original voices and lettering embedded in images or video stay unchanged. This unofficial translation was created with AI assistance. The installer verifies the ZIP and builds the text and Cyrillic font changes locally using your prepared disc files. It preserves the original archives, saves and multiplayer changes.

To restore English, close the game and select **Russian / Русский → Remove** (**Удалить**). If a later build requires a different language pack, install its matching ZIP or remove the old translation.

With RecompLauncher, finish Easy Setup first. Open the Bloodier Edition launcher in the installed package to manage the language pack. When only the local **recompdata** installation is prepared, the launcher uses it automatically. When both standalone and managed games are prepared, it opens the standalone installation. See [managed installations](RECOMPLAUNCHER.md).

## Portable folder layout

The Windows package uses this layout:

```text
Condemned 2 Bloodier Edition.exe   Launcher and setup
Condemned2.exe                    Direct game entry point
assets/                          Your source files and prepared disc data
game/                            Runtime, settings, saves, and shader cache
support/                         Setup components, documentation, and licenses
launcher/                        Installation state
```

Move the **whole folder** together. Leave the installation-state folders in place. Older packages may use **.launcher** instead of **launcher**; do not create a second state folder by hand.

The [Linux AppImage](#experimental-native-linux) keeps its writable files in a separate data folder. Standalone installations default to `$XDG_DATA_HOME/Condemned2-BloodierEdition` or `~/.local/share/Condemned2-BloodierEdition`. Use [Install location](#linux-install-location) to change it. RecompLauncher supplies its own data folder.

<a id="upgrading-to-02"></a>
<a id="upgrading-to-021"></a>
<a id="upgrading-to-03"></a>
<a id="upgrading-to-042"></a>

<a id="upgrading-to-049"></a>

<a id="upgrading-to-050"></a>

## Upgrading to 0.5.1

### Native Linux

**From 0.5.0** — Close the game, back up your saves and settings, then download the new AppImage using **View release**. Make the new file executable and launch it. If your installation used the default folder it opens automatically. To remember a custom location, launch without a `C2_DATA` override and select the existing game data directory under **Install location → Browse…**. Update any shortcuts that still point at the old AppImage.

**From 0.4.9** — The 0.4.9 launcher looks for the older Linux archive. Use **View release** to get the AppImage. Quit the game and launcher, back up the old installation, and preserve **hdd/** and **settings.toml**. To reuse installed game data, open a terminal in the old folder containing **BloodierEdition.sh** and run the following commands. Adjust the download path as needed.

```sh
chmod +x ~/Downloads/Condemned2-BloodierEdition-0.5.1-Linux-x86_64.AppImage
C2_DATA="$PWD" ~/Downloads/Condemned2-BloodierEdition-0.5.1-Linux-x86_64.AppImage
```

Choose **Prepare game**. Keep using that absolute data path in `C2_DATA` on each launch, including in shortcuts. Verify your saved checkpoint before removing the backup. To revert, close the game, restore the backup and run the old launcher. For a managed installation, use RecompLauncher to update.

### Windows

**Wine and Proton.** If the updater rejects a redirected drive or home folder, use the manual steps below. The updated Windows setup checks Linux mount points above the launcher folder and still rejects links inside the package.

On Windows, use the 0.5.0 launcher and choose **Check for updates → Install update** once the release is published. Back up saves and settings first. The launcher verifies the package, restarts, and prepares the new runtime in the existing folder. A local test archive will not appear in the public update checker.

**Use a manual package update for locally supplied 0.5.1 packages.** Public 0.4.1 also requires these steps: its updater stops with `Release manifest includes user content: recomplauncher.json` before replacing package files. That file supports RecompLauncher; do not remove it or disable update validation. Follow the steps below to retain your installed game data, saves and settings.

Earlier versions can use these same manual steps. Launchers distributed with **0.1 and 0.2 only link to downloads**. A 0.4.2 or newer launcher supports [automatic installation of compatible releases](#updates-from-the-launcher) after they are published. It does not discover local build packages.

1. Quit the game normally and close the launcher. Back up the complete save folder and settings file listed below.
2. Obtain the **0.5.1 package for the same platform** as your installation. Open the archive's top-level folder and merge its **contents into your existing game folder**, replacing matching package files. The new launcher must replace the old launcher at the same path; do not nest the archive's versioned folder inside the installation.
3. Leave **assets**, **launcher** installation state, saves, and settings in place. Do not mirror or delete the old folder. This preserves the managed game-data copy and its source metadata for both ISO and extracted-folder installations.
4. Open the updated launcher and choose **Prepare game**. For a runtime update, setup verifies and reuses your installed game data in place, then rebuilds the shaders and game code. It does not extract or copy unchanged game data again, even if the original extracted folder is no longer available. Keep temporary space for the download, recovery copies, shaders and code. Missing or damaged installed files, or selecting different sources, require preparation from your supported ISO or complete extracted folder plus the matching title update.
5. After successful preparation, setup removes superseded **installer-owned** game-data generations. Saves, settings, original sources, and unknown user files are preserved. There is no need to keep a second full installation folder. Launch the game and check your checkpoint before removing your save/settings backup.



If replacement was interrupted or a package file is missing, close the game and launcher and extract the complete package contents over the same folder again. If preparation fails, resolve the reported error and use **Try again**; do not manually delete installation state or prepared data. Replacing package files is a manual operation and is not automatically rolled back. Cleanup deliberately leaves unknown files and folders untouched.

Existing brightness settings are retained. If upgrading from 0.1, the gamma correction introduced in 0.2 can change the picture: check **Video Options** and readjust the slider if needed.

<a id="later-updates-from-the-launcher"></a>

### Updates from the launcher

These Windows steps apply to compatible published releases using a 0.4.2 or newer launcher. Use the manual steps above for a locally supplied package or an installation still running public 0.4.1.

1. Quit the game normally and back up your saves and settings.
2. Choose **Check for updates**. Read the release notes through **View release** if needed.
3. If a newer compatible package is offered, choose **Install update**. The launcher downloads and checks the package, then restarts to replace its files and prepare the new game.
4. Wait for preparation to finish, then choose **Play** and check your checkpoint.

Downloads can be cancelled before installation is handed off. A failed download leaves the existing installation available. If package replacement is interrupted, reopen the launcher for recovery; leave **launcher/update** and its recovery files in place until it finishes. Modified package files are reported instead of overwritten. Saves, settings, original sources, prepared game data and unrelated files stay in place. Runtime updates reuse verified installed game files and rebuild shaders/code; they do not need to re-extract unchanged game data. Temporary space is still required for the download, recovery copies and preparation. Old installer-owned game-data generations are removed only after successful preparation.

## Saves and settings

On Linux, choose **Open folder** in the launcher to see the active data folder. A manager-supplied folder or an explicit `C2_DATA` path takes precedence over a saved [install location](#linux-install-location).

| Data | Windows package | Linux data folder |
| --- | --- | --- |
| Native game saves and checkpoint history | `game/hdd/` | `hdd/` |
| PC settings and key bindings | `game/settings.toml` | `settings.toml` |

An update in the same folder keeps these files in place. To transfer saves to another machine or a separate clean installation:

1. Quit both copies of the game normally.
2. Back up the old save folder and settings file using the paths above.
3. Prepare the destination installation first.
4. Copy the **contents** of the old save folder into the new save folder from the table. Keep all existing subfolders and hidden files. The native save tree already contains an inner **hdd** folder: **game/hdd/hdd/Content** on Windows and **hdd/hdd/Content** on Linux are expected. Do not add another wrapper folder or flatten that tree.
5. If you also want the previous PC settings and bindings, back up the new settings file before replacing it with the old one.
6. Launch the new build and check your checkpoint before removing the backup.

Old bindings remain in effect when you copy settings; newly documented defaults do not overwrite your choices. Use **Reset PC controls** if you want the current defaults.

Developer builds keep their own data beside the runtime, commonly under **out/build/release**. Copy the corresponding **hdd** folder rather than the whole developer output directory. Do not copy installation metadata or caches between different packages as a substitute for preparation.

Quick Save and Quick Load use the game's native save system. They are available only when the current game state permits them, and they are not emulator save states. The **Saves** page also exposes the current checkpoint and archived checkpoints.

## If preparation fails

Use **View log** and retain the exact error. Check that the selected source files are supported, the destination is writable, sufficient disk space is available, and this package's game is closed. Correct the problem, then retry.

A verification failure means the observed bytes did not match the expected content; the message alone does not establish how or where the mismatch occurred. Keep the original files and log while investigating. Do not bypass verification or manually delete **assets/.installed** or **launcher** to force setup to continue.

The launcher does not activate a partially prepared installation. Existing saves and settings are preserved during preparation.

For display changes, the in-game settings offer a **15-second confirmation timer** that reverts an unconfirmed mode. The launcher's **Reduce motion** option disables decorative animation.

## Startup and background play

Choose **Options → Graphics → Cinematics → Skip intro** and select **Apply** to skip the startup videos on the next launch. The default is **Off**. The title prompt, legal screen and story scenes stay in place.

**Options → Graphics → Display → Pause on focus loss** pauses single-player gameplay and audio when you switch windows or minimize the game. Select **Apply** to change it. The default is **On**. Active multiplayer matches keep running.

## Flashlight shadows

Open **Options → Graphics → Quality → Flashlight shadows**, choose **On** and select **Apply**. The default is **Off**. Changes take effect without restarting.

On Windows Direct3D 12, Direct3D 11 and Vulkan, the ordinary flashlight can cast shadows from loaded scenery and models even when they move outside your view. Your own first-person model stays out of the beam. Forensic lights keep their original behavior. Objects that have not loaded yet and effects without a mesh can still lack shadows. The Linux build also passed a 720p flashlight shadow check in Preston Hotel using Mesa 25.2.8 software Vulkan under WSL. Testing on Linux GPU hardware remains open.

## Ambient occlusion

In **Options → Graphics → Quality → Ambient occlusion**, choose **Off**, **Low**, **Medium** or **High**, then **Apply**. The default is **Off**. Changes apply without restarting the game.

This optional FidelityFX CACAO effect adds shading where surfaces meet and in corners. Higher settings use more GPU time. It uses the visible scene's depth, so it cannot account for every surface outside the screen and does not replace the game's original shadow system. Return to **Off** if you see artifacts or need more performance.

## Experimental HDR

HDR is a prototype and defaults to **Off**. On Windows, enable HDR for the intended display in Windows settings before starting the game; the game does not change that operating-system setting for you.

1. Open **Options → Graphics → Display** on a compatible HDR display.
2. Enable **HDR**. Adjust **Peak brightness** for your display and **Paper white** for the brightness of menus and ordinary white content. The initial values are 1,000 and 200 nits respectively.
3. Choose **Apply**, then **Keep** within **15 seconds** if the output looks correct. Choose **Revert**, or let the timer expire, to restore the previous display settings.

Unsupported output or a failed HDR setup falls back to SDR. Disabling HDR restores the normal SDR path, including the native Xbox 360 gamma correction. HDR preserves available scene-highlight headroom; it cannot recover highlights already clipped by the original game. This is not a complete scene-by-scene HDR calibration.

Windows HDR output and HDR together with ambient occlusion have been checked in selected scenes. Native Linux requires a Vulkan display path offering the required FP16/scRGB output format and color space; HDR output on native Linux hardware remains unverified. Neither HDR nor AO has broad hardware or full-campaign acceptance yet.

## Experimental ultrawide

In **Options → Graphics → Display → Aspect ratio**, choose:

| Choice | Behavior |
| --- | --- |
| **Original 16:9** | Default framing, with bars on other display shapes. |
| **Match display** | Matches the selected output resolution or monitor, within 16:9 to 32:9. |
| **21:9** / **32:9** | Uses that fixed ratio, adding bars if the window has a different shape. |

Apply the change and confirm it within **15 seconds**, or let it revert. The wide modes expand supported game cameras horizontally while keeping vertical framing. Menus, prompts, and the HUD stay centered with their original proportions. Cinematic fitting preserves the video proportions; **Fill frame** crops the video to fill the selected picture.

These modes are **experimental**, and physical ultrawide hardware acceptance is still pending. The internal rendering resolution is still based on output height, then resized across the wider picture; extra screen width does not yet guarantee extra horizontal rendering detail. Some world markers may disappear near the new side edges because their original visibility limits remain. Additional cinematic or menu-layout problems may appear. Return to **Original 16:9** if needed, and include your resolution and aspect setting in reports.

## Diagnostic runs

**Diagnostic run** is unchecked each time the launcher starts and is not saved as a preference. Leave it off for normal play. To collect troubleshooting information, check it before choosing **Play**; the choice applies to that game launch only.

A diagnostic launch records runtime output and enables frame captures and crash dumps. Press **F3** in the game when a frame capture is requested. Each run gets its own folder under **launcher/diagnostics**, containing **runtime.log**, **engine.log**, and any captures or crash dumps produced during that run. Older installations using **.launcher** keep their diagnostics there instead.

From 0.3.1, diagnostic runs also record roughly one-second performance summaries and active graphics settings whenever they change. These are UI frame intervals, not GPU timings, and work with the FPS overlay hidden. For a performance report, reproduce the slowdown, close the game, and attach both logs with the location and approximate time it occurred. Mention external frame limiters or overlays; the game cannot read their settings.

Uncheck the option before the next launch, or restart the launcher, to return to normal play. Existing diagnostic files remain available for your report. Review them for personal paths before sharing them.

Release packages contain no recorded logs, captures, crash dumps, or test output. Normal gameplay does not record diagnostic output. Setup and error-recovery logs remain available when needed to explain an installation failure; the checkbox controls gameplay diagnostics, not source verification or setup recovery.

## Experimental native Linux

Use the Linux x86-64 AppImage on a system with x86-64-v2, glibc 2.35 or newer, a supported Vulkan driver, a suitable system C++ runtime and an X11 or Wayland desktop. See the [Linux guide](../linux/README.md). For upgrades, [reuse the installed data folder](#upgrading-to-051).

1. Download the AppImage to a Linux filesystem and mark it executable. From its folder, run

   ```sh
   chmod +x Condemned2-BloodierEdition-0.5.1-Linux-x86_64.AppImage
   ./Condemned2-BloodierEdition-0.5.1-Linux-x86_64.AppImage
   ```

2. To install on a microSD card or another drive, [choose an install location](#linux-install-location) first. Select the ISO or [complete extracted disc folder](#using-an-extracted-disc-folder) and matching title update. You can also place them under **assets/** in the [writable data folder](#saves-and-settings).
3. Choose **Prepare game**. Allow setup to verify and copy the game, apply the title update, prepare shaders and compile the game code. Once ready, choose **Play**.

On Steam Deck, use Desktop Mode for setup and add the AppImage as a non-Steam shortcut. Leave forced Proton compatibility disabled. Steam Deck performance, controls, audio and suspend/resume remain unverified on hardware.

### Linux install location

In the standalone AppImage, select **Install location → Browse…**. Select a mounted card or drive, or press **Ctrl+L** in the chooser and enter its path. For example, mounted Steam Deck cards are often under `/run/media`. Check the suggested **Condemned2-BloodierEdition** folder and free space, then select **Use folder**. Choose an existing installation directly to use its saves and settings. **Choose game folder** still selects the original extracted disc.

The launcher reopens at the selected destination. **Prepare game**, **Play** and `--play` use this location across restarts and AppImage replacements. Switching folders leaves existing data and saves where they are. Selecting a new empty destination starts a separate installation.

Use a writable Linux filesystem such as ext4 with executable files enabled. Setup checks available space again after you choose source files. Avoid symbolic links. If the card is missing, open the launcher without `--play`. Reinsert the card and select **Reconnect**, browse for another installation or select **Use default → Use folder** to return to the default folder.

RecompLauncher controls its own data folder. With a `C2_DATA` override, remove the override to use the picker. For the original 0.5.0 AppImage, use the [manual override](#upgrading-to-051) on every launch.

The native Linux build runs without Wine or Proton. AO, HDR and Flashlight shadows default to Off. The packaged Linux build loaded the Preston Hotel rooftop under WSL with Mesa 23.2.1 and 25.2.8 software Vulkan. Movement, camera controls and the flashlight worked. On Mesa 25.2.8, switching **Graphics > Quality > Flashlight shadows** on and off at 720p changed the pipe shadow while the flashlight stayed on.

Mesa 23.2.1 showed a translucent hand and an overly bright sleeve. We did not see this on Mesa 25.2.8. Earlier tests with different settings crashed or stalled. Hardware Vulkan, Linux audio and bandage fixes, physical controllers, HDR output and Steam Deck performance, audio and suspend/resume remain unverified.

Earlier 0.4.2 checks covered a clean installation from an extracted disc folder, a manual upgrade from public 0.4.1 and an offline updater test. Live release discovery and launcher restart remain unverified.
