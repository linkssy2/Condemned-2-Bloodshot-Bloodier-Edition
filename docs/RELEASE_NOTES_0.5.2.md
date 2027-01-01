# Condemned 2 Bloodshot · Bloodier Edition 0.5.2

Both launchers now check GitLab for stable updates. The Windows installer
verifies the archive size and SHA-256 digest before it replaces files.
The optional Russian translation is available from this release and through
the launcher. The Windows and Linux game binaries are unchanged from 0.5.1.

**Download 0.5.2 manually once.** Earlier launchers still use the old release
feed. Back up your saves and settings before switching.

## Windows

1. Quit the game and close the launcher. Back up `game/hdd/` and `game/settings.toml`.
2. Extract the Windows ZIP. Merge the **contents** of its top-level folder into the existing game folder, replacing matching package files. Keep your assets and launcher state.
3. Open the updated launcher and choose **Prepare game**. Check your checkpoint before removing backups.
4. For future releases use **Check for updates → Install update**.

## Linux

Close the game and launcher. Make the new x86-64 AppImage executable and
launch it with your existing data folder. Update any shortcuts. For future
releases use **Check for updates → View release** and replace the AppImage.

## Requirements and limitations

A new setup requires your own supported Xbox 360 disc files and matching title
update. The source ZIP contains developer files. Use SHA256SUMS.txt to verify
downloads. RecompLauncher installations continue to use the manager's update
process. Native Linux support remains experimental. Live gameplay, Steam Deck
hardware and external catalog availability have not been verified for this build.
