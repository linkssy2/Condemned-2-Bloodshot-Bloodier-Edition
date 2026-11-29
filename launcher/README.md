# Condemned 2 Bloodshot: Bloodier Edition

Open **Condemned 2 Bloodier Edition.exe**.

This is **version 0.2**, an early build. Bugs and unfinished behavior are expected.

After preparation, **Condemned2.exe** starts the game directly. Keep it beside the launcher and the **game** folder.

The launcher runs every preparation step automatically, including shader compilation. Tools under **support/payload** are internal components; there is no separate shader-preparation application to open.

Place your Xbox 360 Condemned 2 Bloodshot ISO and matching title update in the **assets** folder, or select them in the launcher. Choose **Prepare game**. The launcher verifies the original files, applies the title update, prepares shaders, and builds the game code. Choose **Play** once preparation finishes.

The supported disc contents and title update are checked against the edition used by this build. An unsupported or damaged file produces an error without activating a partial installation. Preparation can be cancelled and retried. Keep the source files available until preparation completes.

The portable folder stays organized after installation:

- **assets** holds your ISO, title update, and prepared disc data.
- **game** holds the runtime, shader cache, settings, and saves in **game/hdd**.
- **support** holds setup components and documentation.
- **launcher** holds installation state. Leave it in place.

Move the entire folder together. Use a writable location; no system Python, compiler installation, administrator access or online download is required. Windows 10/11 x64, .NET Framework 4.8, a Direct3D 12-capable graphics driver and an x86-64-v2 CPU are required. A removable drive must support files larger than 4 GB (for example NTFS or exFAT).

Shader preparation compiles the original guest shaders into DXIL using the same translator and title fixes as gameplay. Hardware-specific graphics pipelines and shader combinations discovered during gameplay can still be created on first use.

Use **Reduce motion** to stop decorative animation. Windows animation preferences are also respected. All controls support keyboard focus and activation.

**Check for updates** checks the project's published GitHub releases when you choose it. If a newer numbered version is available, **View release** opens its download page. It never downloads or installs updates automatically. An offline or failed update check does not block preparation or play.

Before updating, quit the game, close the launcher, and back up **game/hdd/** and **game/settings.toml**. Extract the Windows 0.2 archive's top-level folder **contents over your existing installation**, replacing matching package files. Do not nest the versioned folder inside the installation. Leave **assets**, installation state, saves, and settings in place, then open the updated launcher and choose **Prepare game**.

Preparation needs temporary space for new game data. Once the new installation is verified and activated, setup removes superseded installer-owned game-data folders. Your saves, settings, original ISO/title update, and unknown user files remain untouched; a second full installation is not required. If package replacement is interrupted, close the game and launcher and extract the complete package again. Preparation failures can be retried with **Try again** after correcting the error. Manual package replacement is not automatically rolled back. Check your checkpoint before removing your save/settings backup.

**Diagnostic run** is off whenever the launcher opens. Select it before **Play** to record troubleshooting output and enable F3 frame captures for that game session. Results stay in a separate run folder under **launcher/diagnostics** (or **.launcher/diagnostics** in an older installation). Normal play does not create diagnostic logs or captures. Setup and error-recovery logs remain available through **View log**. Release packages contain no existing logs, captures, debug symbols, or personal data.

If preparation fails, read the displayed error and use **View log**. Correct the missing file, free disk space, or close a running copy of this package's game, then retry. Existing saves and settings are preserved. Do not delete the **assets/.installed** or **launcher** folders manually. Older packages using **.launcher** remain supported; keep only one state folder.

The unprepared package includes no ISO, title update, playable disc data or prebuilt guest-code DLL. Those are prepared from your files during installation. The launcher uses the cover art and native menu images and fonts for its presentation. Component notices are in **support/licenses** and beside their runtimes.
