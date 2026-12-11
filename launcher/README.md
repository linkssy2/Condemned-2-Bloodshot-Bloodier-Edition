# Condemned 2 Bloodshot: Bloodier Edition

Open **Condemned 2 Bloodier Edition.exe**.

This is **version 0.4.2**, an early build. Bugs and unfinished behavior are expected.

In-game **Graphics > Quality** includes optional FidelityFX CACAO ambient occlusion (Off, Low, Medium or High) and **Flashlight shadows**. **Graphics > Display** includes an experimental HDR toggle, peak brightness and paper white. These effects default to **Off**. Enable Windows HDR first for HDR output; use the 15-second Keep/Revert preview when applying display changes. Fullscreen videos hide the cursor and restore the normal cursor behavior afterward.

After preparation, **Condemned2.exe** starts the game directly. Keep it beside the launcher and the **game** folder.

The launcher runs every preparation step automatically, including shader compilation. Tools under **support/payload** are internal components; there is no separate shader-preparation application to open.

Supply your Xbox 360 Condemned 2 Bloodshot ISO or a complete extracted disc folder, plus the matching title update. Use **Choose ISO** or **Choose game folder**, then select the title update and choose **Prepare game**. The launcher verifies the original files, applies the title update, prepares shaders, and builds the game code. Choose **Play** once preparation finishes.

For **Choose game folder**, select the disc root containing **default.xex** and `Layer*.Arch*` files. Keep the complete supported extraction, including **$systemupdate** and all other expected manifest files. A patched executable or an old **assets/.installed** folder is not an original disc source. The matching title update is still required. Setup verifies and copies the expected files into its own **assets/.installed** generation; it does not modify your extracted folder.

The launcher also detects sources in **assets** automatically: either an ISO, extracted files directly inside **assets**, or one immediate child folder containing **default.xex**. If it finds multiple possible sources, select the intended ISO or folder explicitly. Keep the title update in **assets** or select it separately.

The supported disc contents and title update are checked against the edition used by this build. An unsupported or damaged file produces an error without activating a partial installation. Preparation can be cancelled and retried. Keep the source files available until preparation completes.

The portable folder stays organized after installation:

- **assets** holds your supplied sources and managed prepared disc data.
- **game** holds the runtime, shader cache, settings, and saves in **game/hdd**.
- **support** holds setup components and documentation.
- **launcher** holds installation state. Leave it in place.

Move the entire folder together. Use a writable location; no system Python, compiler installation, administrator access or online download is required. Windows 10/11 x64, .NET Framework 4.8, a Direct3D 12-capable graphics driver and an x86-64-v2 CPU are required. A removable drive must support files larger than 4 GB (for example NTFS or exFAT).

Shader preparation compiles the original guest shaders into DXIL using the same translator and title fixes as gameplay. Hardware-specific graphics pipelines and shader combinations discovered during gameplay can still be created on first use.

Use **Reduce motion** to stop decorative animation. Windows animation preferences are also respected. All controls support keyboard focus and activation.

**Check for updates** checks the project's published GitHub releases when you choose it. If a newer numbered Windows package is available with a verified download checksum, **Install update** downloads and verifies it, then restarts the launcher to replace package files and prepare the updated game. **View release** still opens its release notes. Checking alone never installs anything; an offline check does not block preparation or play.

Quit the game before selecting **Install update**. Downloads can be cancelled before the launcher hands off installation. The updater keeps recovery copies until package replacement finishes, then removes them. If installation is interrupted, reopen the launcher to recover. Saves, settings, original source files, and prepared game data remain in place. Modified package files are reported instead of overwritten. Keep enough temporary space for the download, recovery copies, and game preparation.

**Use a manual package update to reach 0.4.2.** The updater shipped with public 0.4.1 rejects the new `recomplauncher.json` file before replacing anything. Do not remove that file or disable validation. Earlier versions can use the same manual steps; launchers from 0.1 and 0.2 only link to downloads. The updated launcher supports **Install update** for later compatible releases.

Before updating, quit the game, close the launcher, and back up **game/hdd/** and **game/settings.toml**. Merge the Windows 0.4.2 archive's top-level folder **contents over your existing installation**, replacing matching package files. Do not nest the versioned folder inside the installation or mirror/delete the old folder. Leave **assets**, **launcher** installation state, saves, and settings in place, then open the updated launcher and choose **Prepare game**.

Runtime updates verify and reuse installed game data in place, then rebuild shaders and game code. Unchanged game data is not extracted or copied again, including installations prepared from a folder. The managed copy and source-selection metadata survive updates; the original extracted folder is no longer needed for these runtime updates. Keep temporary space for downloads, recovery copies, shaders and code. Missing or damaged installed files, or selecting different sources, require verification and preparation from your ISO or complete extracted folder plus the matching title update. After successful preparation, setup removes superseded installer-owned game-data folders. Your saves, settings, original sources, and unknown user files remain untouched. If package replacement is interrupted, close the game and launcher and extract the complete package again. Preparation failures can be retried with **Try again** after correcting the error. Manual package replacement is not automatically rolled back. Check your checkpoint before removing your save/settings backup.

**Diagnostic run** is off whenever the launcher opens. Select it before **Play** to record troubleshooting output and enable F3 frame captures for that game session. Results stay in a separate run folder under **launcher/diagnostics** (or **.launcher/diagnostics** in an older installation). Normal play does not create diagnostic logs or captures. Setup and error-recovery logs remain available through **View log**. Release packages contain no existing logs, captures, debug symbols, or personal data.

If preparation fails, read the displayed error and use **View log**. Correct the missing file, free disk space, or close a running copy of this package's game, then retry. Existing saves and settings are preserved. Do not delete the **assets/.installed** or **launcher** folders manually. Older packages using **.launcher** remain supported; keep only one state folder.

The unprepared package includes no ISO, title update, playable disc data or prebuilt guest-code DLL. Those are prepared from your files during installation. The launcher uses the cover art and native menu images and fonts for its presentation. Component notices are in **support/licenses** and beside their runtimes.
