# Version 0.4.2

## Updating from an existing installation

**Use a manual package update for this release.** The updater shipped with public 0.4.1 rejects the new `recomplauncher.json` file before replacing package files. Do not remove that file or disable validation.

1. Quit the game and close the launcher. Back up your saves and settings: `game/hdd/` and `game/settings.toml` on Windows; `hdd/` and `settings.toml` on Linux.
2. Download the matching platform package below. Merge the **contents of its top-level folder into your existing installation**, replacing matching package files. Do not nest the versioned folder or mirror/delete the existing installation. Preserve executable permissions on Linux.
3. Keep `assets/`, `launcher/` installation state, saves and settings in place. Open the updated launcher and choose **Prepare game**. Valid installed game data is reused without requiring the original ISO, extracted source folder or title update again.

If manual copying is interrupted, repeat the complete package copy with both applications closed. Manual replacement has no automatic rollback. Keep your backup until the game loads your checkpoint. See the [full installation and upgrade instructions](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/blob/v0.4.2/docs/INSTALL.md#upgrading-to-042).

## Changes since 0.4.1

- Adds **Choose game folder** to both launchers. A complete supported original disc extraction can be installed alongside the existing ISO option. Setup verifies and copies the required files without modifying the source folder; the matching title update is still required for a first installation.
- Corrects further red/pink bright-edge errors in HDR film grading and final display scaling. The changes preserve bright neutral edges without reducing overall exposure or desaturating the scene.
- Fixes the changing dark-triangle sleeve flicker seen in the Rock Bottom opening cutscene with the Windows Vulkan renderer.
- Adds optional **Graphics > Quality > Flashlight shadows**, default **Off**. The local body and equipped weapon no longer block their own flashlight beam. The option is translated into all four supported languages.
- Adds [RecompLauncher integration](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/blob/v0.4.2/docs/RECOMPLAUNCHER.md), including setup progress, game-session lifetime and portable save/settings locations. This does not register the game in RecompLauncher's catalog. Its input picker remains ISO-based; folder installation uses the standalone launcher or command line.
- Adds pressed/released animation to supported repeated-input keyboard/mouse prompts, following the original prompt timing and existing bindings.
- Corrects audio submix processing order that could mute a route when an upstream submix was created after its destination.

The language, menu, graphics and gameplay improvements from earlier releases remain included. Diagnostics remain opt-in. Ambient occlusion, HDR and Flashlight shadows default to **Off**.

## Downloads

- **Windows:** `Condemned2-BloodierEdition-0.4.2-Windows.zip`
- **Linux (experimental):** `Condemned2-BloodierEdition-0.4.2-Linux-experimental.tar.gz`
- **Source:** `Condemned2-BloodierEdition-0.4.2-Source.zip`

Check downloads against `SHA256SUMS.txt`. For a first installation, supply your own supported Xbox 360 ISO or complete extracted disc folder, including `$systemupdate`, plus the matching title update. Packages exclude playable game data, prebuilt guest-code DLL/SO files, saves, settings, diagnostic logs and captures. Documented presentation artwork, fonts and icons are included.

## Verification and limits

Real Windows ISO/folder installations and a native Linux folder installation under WSL passed title-update application, shader/game-code preparation and deep integrity checks. Manual upgrades from public 0.4.1 preserved all 86 installed disc files and save/settings test files with the original ISO/TU absent. Current updater binary replacement and cleanup passed isolated offline tests on both platforms; the old public updater's rejection remains as described above.

The installation tests did not launch gameplay, load real saved checkpoints, or exercise live release discovery and launcher restart. Linux remains experimental; these native WSL checks do not establish desktop Linux, Proton or Steam Deck hardware acceptance. Full campaign and broad hardware testing remain outstanding.

The Vulkan sleeve correction was checked in the reported opening cutscene on one Windows/NVIDIA system. The HDR filtering corrections passed production-shader checks, but the exact reported HDR scene has not been replayed on native DX11 or Vulkan. Flashlight shadow coverage remains incomplete for some props and scenery. The audio fix addresses a reproduced routing defect; it does not establish that every reported missing ambience scene is resolved. Full RecompLauncher desktop and cloud-save acceptance remains unverified.

Project and third-party acknowledgements remain in the [integration credits](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/blob/v0.4.2/docs/INTEGRATION_CREDITS.md) and packaged license notices.
