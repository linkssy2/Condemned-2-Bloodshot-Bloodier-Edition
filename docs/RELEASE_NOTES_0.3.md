# Bloodier Edition 0.3

[Project home](../README.md) · [Install and upgrade](INSTALL.md#upgrading-to-03) · [Controls](../CONTROLS.md) · [Previous release](RELEASE_NOTES_0.2.1.md)

**0.3 adds the RexLiveless Guide, opt-in Player Match matchmaking and a ragdoll setting alongside investigation prompts and new controller artwork.** This remains an early build. Native Linux, HDR and ultrawide support remain experimental.

## Changes since 0.2.1

- **Multiplayer mouse controls:** lobby buttons, the in-game pause menu and Options respond to mouse input. Returning from pause or changing graphics settings releases menu input so movement works again.
- **Standing gun melee:** the dedicated Gun Melee binding performs a standing bash in multiplayer; normal left-click remains shooting.
- **Multiplayer menu stability:** fixed removed-menu access when returning to the main menu. Single-player save options are disabled during multiplayer.

- **Prepared-game launch fix:** the runtime accepts verified activation records written by transactional updates, while retaining legacy compatibility and manifest integrity checks.

- **RexLiveless Guide:** account, profile and online-service pages use the existing PC UI, input and graphics runtime. The adaptation retains Xbox360XEXRecomp's CPU and renderer.
- **Guide input recovery:** Windows clears stale Alt-key releases after task switching so closing the Guide does not leave menus blocked. Instant Action no longer shows the obsolete TBD placeholder.
- **Opt-in online menus:** Xbox Live and Instant Action become available only while an online account is authenticated and connected. Signing out or losing the service connection restores the offline menu behavior. Offline profile identity, save ownership and settings remain preserved.
- **Player Match matchmaking:** native session advertisement, search, joining and readiness now connect through the replacement service client. Two Windows game instances used Instant Action to enter the same Player Match lobby and start Deathmatch on Burnback Alley with a local mock directory.
- **Ragdoll Changes setting:** **Graphics > Quality > Ragdoll Changes** switches the added ragdoll behavior On or Off. The default is **On**; changes persist with the other graphics settings, and disabling it releases active added interactions safely.
- **Ambience loop playback:** pending decoded samples now finish before a whole-buffer sound repeats. The existing FFmpeg decoder stays in place; the separate research decoder is not bundled.
- **Runtime updates reuse verified game data:** preparation checks installed game files in place, then rebuilds shaders and game code without extracting unchanged data again. Missing or damaged files, or different source files, require normal source verification and extraction.
- **Verified generated files:** game-code preparation now checks generated files against the complete expected output, uses verified fresh copies for changes or inconsistent reads, and reports failed writes. This prevents the observed corrupted `#define` read from being passed silently to the compiler.
- **SCU dialogue prompts:** Select and Scroll now use the appropriate mouse/keyboard prompts, with the native Xbox A backing removed when a replacement is shown.
- **More in-game prompt coverage:** response and activation prompts, tutorial/objective text, magnet-crane movement and Challenge Begin/Restart/Quit prompts receive replacements. Response prompts no longer depend on the weapon HUD being visible.
- **Investigation input:** notebook replacement choices follow the native selection route, and opening a native menu releases investigation input.
- **PlayStation and Nintendo Switch artwork:** newly generated, textured button sprites match the worn, beveled Xbox 360 presentation. Supported menus, inline tutorials and crow helpers, investigations, camera and GPS prompts use the active controller's family. Settings footer and cancel labels follow the same selection.
- **Automatic controller-family selection:** supported PS3/PS4/PS5 controllers and Switch Pro/Joy-Con devices use the matching symbols after meaningful controller input. Using mouse or keyboard restores the bound PC prompts. Xbox retains its original artwork.
- **Offline and System Link menu access for testing:** Bloodshot Fight Club and **Multiplayer > System Link** are accessible, while native challenge and other locked-content rules remain enforced. This opens the native menus for testing; native System Link discovery, joining, hosting and gameplay have not been verified.

Controller actions keep the same physical positions: Xbox A/B/X/Y corresponds to PlayStation Cross/Circle/Square/Triangle and Switch B/A/Y/X. PlayStation Objectives uses the controller's Share/Create/Select function, not a touchpad click. Unknown devices, Steam Input and other remappers that expose an Xbox controller use Xbox prompts.

Offline and System Link Select, Back, Refresh and Match Settings actions reuse the active-device prompt handling already included in this update. Locked choices may correctly omit Select.

The launcher updater, AO/HDR options, FMV cursor handling and earlier fixes remain included. Ambient occlusion and HDR still default to **Off**. See the [0.2.1 notes](RELEASE_NOTES_0.2.1.md) for those features and their limits.

## Downloads and installation

| Download | Purpose |
| --- | --- |
| **Condemned2-BloodierEdition-0.3-Windows.zip** | Windows launcher, runtime and setup tools. |
| **Condemned2-BloodierEdition-0.3-Linux-experimental.tar.gz** | Experimental native Linux launcher and runtime. |
| **Condemned2-BloodierEdition-0.3-Source.zip** | Project source, patched SDK, build instructions and tests. |
| **SHA256SUMS.txt** | Download checksums. |

For a first installation, extract the complete platform package into a new writable folder. Supply your supported Xbox 360 ISO and matching title update, then choose **Prepare game**. On Linux, extract on a native Linux filesystem, preserve executable permissions and run **`./BloodierEdition.sh`**. The source ZIP is for development.

From **0.2.1 or later**, use **Check for updates**, then **Install update** when the newer compatible release is available. Back up saves and settings first. The launcher downloads and verifies the package, restarts and prepares the updated game in the same folder.

Launchers from **0.1 and 0.2** require one manual upgrade. Close the game and launcher, back up saves/settings, and extract the new platform package's contents over the existing installation. Do not nest the archive's versioned folder. Preserve **assets**, installation state, saves and settings, then choose **Prepare game**. See the [complete installation and recovery guide](INSTALL.md#upgrading-to-03).

Temporary space is still required for downloads, recovery copies, shaders and game code. Runtime updates reuse verified installed game data. Superseded installer-owned game-data generations are removed only after successful preparation. Saves, settings, original source files and unrelated files are preserved.

## Verification and remaining limits

Windows and native Linux builds and focused input checks passed. Verification includes native dialogue/prompt fixtures, SDL virtual-controller polling, controller-family selection, ImGui prompt rendering, and GPS shader/raster checks. The generated artwork is embedded in the runtime; its source images and generation notes are included in the source package.

The Windows RexLiveless suite passed 6/6 tests; the native Linux combined settings/Guide suite passed 7/7. These include real loopback HTTP/UDP matchmaking, async completion, capacity rejection, leave/delete, service-failure recovery and QoS listener state. Separately, two real Windows titles found and joined a Player Match through Instant Action, displayed both players, replicated Ready and entered Burnback Alley gameplay for approximately two minutes. Instant Action's default Ranked type correctly did not select the Player Match. This used a local mock directory, not the production service.

Internet/NAT or relay behavior, production accounts/services, ranked arbitration, voice chat, sustained combat synchronization, match completion and actual Linux multiplayer remain unverified. The live run reported a voice-recording format error; it does not establish voice support. Six original sounds produced identical aligned PCM in the audio comparison, but arbitrary subrange loops and all game audio have not been accepted.

These checks do not establish physical PlayStation/Switch controller acceptance, live coverage of every new prompt, or a full campaign playthrough. New dialogue, Challenge behavior and the newly accessible offline/System Link menus still need player testing. Broad GPU testing, native Linux HDR output and Steam Deck hardware acceptance remain outstanding. Earlier AO/HDR validation and limitations remain as documented for 0.2.1.

## Package contents and credits

Player packages include presentation artwork, fonts, icons and controller-prompt artwork. They exclude the ISO, title update, playable game data, prebuilt guest-code DLL/SO, saves, personal settings, recorded diagnostics and debug symbols. You supply the supported game files. Gameplay diagnostics remain opt-in; the source ZIP includes development tests and build documentation.

Built with **[Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp)** by **[TGP482](https://github.com/TGP482)**. The Guide and replacement service client credit **[masterspike52/RexLiveless](https://github.com/masterspike52/RexLiveless)**, **[SolarCookies/RexLiveless](https://github.com/SolarCookies/RexLiveless)** and their contributors. Audio research credits **Xenia Edge**, heel, has207/FFmpeg and upstream FFmpeg. See the [integration credits](INTEGRATION_CREDITS.md) and [RexLiveless provenance and licensing status](REXLIVELESS_PROVENANCE.md).

Existing game, SDK, XeGTAO and gamma-research acknowledgements remain in the [project credits](../README.md#credits-and-licensing). New Bloodier Edition project code is MIT-licensed; this does not relicense RexLiveless, other third-party code or original assets.
