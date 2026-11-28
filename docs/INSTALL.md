# Installation and saves

[Project home](../README.md) · [Controls](../CONTROLS.md) · [Release notes](RELEASE_NOTES_0.1.md)

## Windows requirements

- Windows 10 or 11, 64-bit.
- An x86-64-v2-capable CPU and a Direct3D 12-capable graphics driver.
- .NET Framework 4.8.
- A writable folder and enough free space for your source files, extracted game data, and preparation files.
- Your own supported **Condemned 2: Bloodshot Xbox 360 disc image and matching title update**.

Setup checks the exact supported inputs; not every disc revision or title update is interchangeable. See the [supported executable identity](BUILDING.md#game-inputs) and [title-update reference](../tools/title_update/README.md).

For a removable drive, use a filesystem that supports files larger than 4 GB, such as NTFS or exFAT. The release package carries its setup tools; you do not need to install Python or a compiler.

## First installation

1. Open the [releases page](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases) and download the Windows release ZIP. GitHub's automatically generated **Source code** archives are for development and are not the playable package.
2. Extract the entire ZIP into a **new, empty, writable folder**. Do not run it from inside the ZIP.
3. Place your disc image and title update in **assets**. You can also use the launcher's file-selection buttons.
4. Run **Condemned 2 Bloodier Edition.exe**.
5. Choose **Prepare game**. Setup verifies the sources, extracts the required files, applies the title update, prepares guest shaders, and builds the game code.
6. Wait for preparation to finish, then choose **Play**.

For a clean install, do not copy an old **assets/.installed** folder or old **launcher** installation metadata into the new folder. Copy only your original ISO and title update, or select those originals from their existing location. Transfer your saves separately after preparation using the instructions below.

Shader preparation is part of the launcher. There is no separate shader-preparation application to open. Graphics pipelines specific to your GPU, and combinations first encountered during gameplay, may still be created on first use.

After preparation, **Condemned2.exe** starts the game directly. Keep that executable beside the launcher and the rest of the package.

**Check for updates** contacts this project's GitHub releases page and offers a link when a newer release is available. It does not download or replace your installation. Preparation and play do not require this optional check.

## Portable folder layout

```text
Condemned 2 Bloodier Edition.exe   Launcher and setup
Condemned2.exe                    Direct game entry point
assets/                          Your source files and prepared disc data
game/                            Runtime, settings, saves, and shader cache
support/                         Setup components, documentation, and licenses
launcher/                        Installation state
```

Move the **whole folder** together. Leave the installation-state folders in place. Older packages may use **.launcher** instead of **launcher**; do not create a second state folder by hand.

## Saves and settings

| Data | Location in the portable package |
| --- | --- |
| Native game saves and checkpoint history | `game/hdd` |
| PC settings and key bindings | `game/settings.toml` |

To transfer saves to a newer build:

1. Quit both copies of the game normally.
2. Back up the old **game/hdd** folder and **game/settings.toml**.
3. Extract and prepare the newer release in a separate folder.
4. Copy the old **game/hdd** contents into the new **game/hdd**, keeping the same folder structure. Avoid creating **game/hdd/hdd**.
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

Uncheck the option before the next launch, or restart the launcher, to return to normal play. Existing diagnostic files remain available for your report. Review them for personal paths before sharing them.

Release packages contain no recorded logs, captures, crash dumps, or test output. Normal gameplay does not record diagnostic output. Setup and error-recovery logs remain available when needed to explain an installation failure; the checkbox controls gameplay diagnostics, not source verification or setup recovery.

## Experimental native Linux

Download **Condemned2-BloodierEdition-0.1-Linux-experimental.tar.gz**. The package needs Linux x86-64-v2, glibc 2.35 or newer, a suitable system C++ runtime, a supported Vulkan driver, and an X11 or Wayland desktop. See the [full Linux requirements](../linux/README.md#portable-setup).

1. Extract the `.tar.gz` **on Linux** into a new, empty, writable folder on a native Linux filesystem such as ext4. Keep executable permissions and the complete folder structure. Do not install or run from WSL's Windows-mounted filesystem.
2. Create an **assets** folder inside the extracted package if it is absent. Copy your original supported ISO and matching title update there, or select their existing locations in the launcher. Do not copy old prepared data or installation metadata.
3. Open a terminal in the extracted package folder and start the native launcher:

   ```sh
   ./BloodierEdition.sh
   ```

4. Choose **Prepare game**. Wait for source verification, extraction, title updating, shader preparation, and game-code preparation to finish.
5. Choose **Play**. Keep the complete package together when moving it.

The launcher bundles Python, GTK and the compilation tools; you do not need to install a development toolchain. For troubleshooting and Linux save locations, use the [Linux launcher guide](../launcher/linux/README.md).

**Steam Deck:** perform these steps in Desktop Mode on the internal Linux filesystem or an ext4-formatted card. Add **BloodierEdition.sh** as a non-Steam shortcut, set the shortcut's working directory to the extracted folder, and leave forced Proton compatibility disabled. This native package does not require Wine or Proton. Steam Deck performance, controls, audio and suspend/resume remain unverified on hardware.

This is a native Linux path, without Wine or Proton. The experimental 0.1 build uses the same title sources as Windows. Earlier Linux builds have been exercised under WSLg, but broad Linux and Steam Deck hardware, performance, controls, audio, and suspend/resume testing remains outstanding. Follow the notes for the specific Linux package you download.
