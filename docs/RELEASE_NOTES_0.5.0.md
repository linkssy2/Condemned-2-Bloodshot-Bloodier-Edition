# Bloodier Edition 0.5.0

## Controller prompts and the opening sequence

- The PlayStation Options icon fits between the words on the title screen. Create now uses the three-ray symbol in the objectives hint.
- Seven tutorial diagrams and three sets of trigger labels now follow the PlayStation or Nintendo controller layout. Xbox and keyboard prompts keep their existing behavior.
- The opening brick hit no longer flashes back to the alley during the whiteout. The original flashes and fade remain intact.

Thanks to [Afri24](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues/23) for reporting these issues.

## Launcher and game settings

- Both Windows direct-launch shortcuts now use the same RexLiveless setup as **Play**.
- The launcher starts with the cover and switches to the original menu artwork when it finds the installed game, ISO or extracted disc.
- Added RecompLauncher setup and direct play with a separate managed data folder. RecompLauncher handles updates for its installations.
- The Options menu avoids repeatedly scanning saves and display modes as you move the pointer. Under **Graphics**, find **Skip intro** in **Cinematics** and **Pause on focus loss** in **Display**.
- Successful startup checks and normal Play no longer create launcher logs. **Diagnostic run** applies to one launch. Setup and error logs remain available for troubleshooting.
- DX12, DX11 and Vulkan skip extra performance tracking during normal play. The optional FPS display still works.

## Optional Russian text

Prepare the game, close it and select **Russian / Русский** in the launcher. Choose **Download and install**, or choose **Install from local ZIP** and select **Condemned2-Russian.zip** without extracting it. Use Auto or English as the base language. Turn on subtitles under **Options → Controls** and apply the change.

The AI-assisted translation covers menus and subtitles. The original audio remains in place. Use **Remove / Удалить** to return to English. Reports of translation or layout issues are welcome.

## Downloads

| File | Use |
| --- | --- |
| Condemned2-BloodierEdition-0.5.0-Windows.zip | Windows x64 |
| Condemned2-BloodierEdition-0.5.0-Linux-x86_64.AppImage | Experimental native Linux x86-64 |
| Condemned2-Russian.zip | Optional translation for both platforms |
| Condemned2-BloodierEdition-0.5.0-Source.zip | Development source and build instructions |
| SHA256SUMS.txt | Download checksums |

For a new installation, supply your own supported Xbox 360 ISO or complete extracted disc folder and matching title update. Choose **Prepare game**, then **Play**.

## Upgrading from 0.4.9

Close the game and back up your saves and settings first.

**Windows** — Use **Check for updates → Install update** after publication. To install a local ZIP, close the launcher, merge the contents of the ZIP’s top-level folder into the existing game folder and keep the existing **assets**, **launcher**, **game/hdd** and **game/settings.toml**. Open the updated launcher and choose **Prepare game**.

**Linux** — The native build now ships as an AppImage. Use **View release** in 0.4.9 and download it manually. To reuse installed files, open a terminal in the old folder containing **BloodierEdition.sh**. Adjust the download path as needed.

```sh
chmod +x ~/Downloads/Condemned2-BloodierEdition-0.5.0-Linux-x86_64.AppImage
C2_DATA="$PWD" ~/Downloads/Condemned2-BloodierEdition-0.5.0-Linux-x86_64.AppImage
```

Choose **Prepare game** once. Keep using the same absolute data path in **C2_DATA** on each launch. Verify your checkpoint before retiring the old installation. To revert, close the game and launcher, restore your backup and run the previous launcher.

## Looking for a match?

Join the [Condemned community Discord](https://discord.gg/ygswhWuTu) to find players and arrange matches.
