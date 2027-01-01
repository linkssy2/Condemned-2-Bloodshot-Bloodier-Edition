# Condemned 2 Bloodshot · Bloodier Edition 0.5.3

## Launcher updates

The standalone Windows and Linux launchers check GitHub and GitLab for the
newest compatible stable release. When one host is unavailable, the other
can still provide an update. If a Windows download stops, the launcher
retries once on the other host when the version, filename, size and SHA-256
match. Linux opens the release page for manual AppImage replacement.

RecompLauncher manages its own updates. Its Windows and Linux profiles
work with either release host. If setup rejects an input, it identifies
the game or title update so you can replace the right file. Save locations
and backup order stay the same.

## Windows

After setup, open `Condemned2.exe` to start the game directly. The new C#
shortcut uses the same .NET Framework as the launcher. It passes command-line
arguments to the native game, waits for it to close and returns its exit code.
Keep the shortcut beside the `game` and `support` folders.

The Windows ZIP is about 9.7 MB smaller than 0.5.2. The native game build
omits unused code, the launcher embeds its artwork once and setup shares the
game's DirectX shader compiler libraries.

## Upgrading

Back up your saves and settings and quit the game before updating.
The 0.5.2 launcher checks GitLab only. If the release is missing there,
download the matching package manually from GitHub.

- **Windows 0.5.2** — Choose **Check for updates → Install update** once the
  release is available. Let the launcher finish preparing the updated runtime.
- **Earlier Windows builds or a local ZIP** — Close the launcher. Merge the
  contents of the ZIP's top-level folder into your existing installation,
  replacing matching package files. Keep your assets, launcher state,
  `game/hdd/` and `game/settings.toml`. Open **Condemned 2 Bloodier Edition.exe**
  and choose **Prepare game**.
- **Native Linux** — Version 0.5.2 can open the download page with
  **Check for updates → View release**. For older builds, download the new
  AppImage from GitHub or GitLab. Close the launcher, make the replacement executable
  and open it with the same data folder. Update any shortcuts. The Linux game
  runtime is unchanged and remains experimental.
- **RecompLauncher** — Use the manager's own update process.

## First installation

Use your own supported Xbox 360 disc files and matching title update.
On Windows, open **Condemned 2 Bloodier Edition.exe** and choose
**Prepare game** before using direct play. The Russian translation is optional.
The source ZIP is for developers. Use `SHA256SUMS.txt` to verify the downloads.
