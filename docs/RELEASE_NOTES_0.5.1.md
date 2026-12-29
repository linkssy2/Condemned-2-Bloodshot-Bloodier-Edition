# Bloodier Edition 0.5.1

## Choose where to install on Linux

In the standalone AppImage, open **Install location → Browse…**. Select a mounted microSD card, another drive or an existing Bloodier Edition installation. Check the proposed folder and free space, then select **Use folder**.

- The launcher remembers your selection across restarts and AppImage replacements. **Play** and `--play` use the same folder.
- Switching folders leaves your previous installation and saves in place. To keep playing an existing save, select the folder containing that installation’s **assets** and **launcher** folders.
- If a drive is missing, open the launcher and choose **Reconnect**, browse to another location or choose **Use default → Use folder**.
- Use a writable Linux filesystem such as ext4 with execution enabled. The launcher checks storage compatibility before switching. **Choose game folder** still selects your original extracted disc.

Thanks to **Shockwave508** for [requesting external install locations](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/issues/24). Testing used simulated removable storage under Linux. Physical Steam Deck and microSD testing remains open.

## Updating from 0.5.0

Back up your saves and settings first. Both standalone launchers now skip GitHub prereleases when checking for a stable update.

**Windows** — Select **Check for updates → Install update**. On restart, the launcher checks your existing installation and skips extraction and compilation if the game is already ready to play.

For a local update, close the game and launcher, then merge the contents of the ZIP’s top-level folder into the existing installation. Keep your **assets**, **launcher**, **game/hdd** and **game/settings.toml**.

**Linux** — Select **View release**, download the AppImage and mark it executable. The default installation opens automatically. To save a custom path, start without `C2_DATA` and choose **Install location**. An explicit `C2_DATA` still takes priority. Update shortcuts to point to the new AppImage.

**RecompLauncher** continues to manage its own updates and data location.

## Downloads

| File | Use |
| --- | --- |
| Condemned2-BloodierEdition-0.5.1-Windows.zip | Windows x64 |
| Condemned2-BloodierEdition-0.5.1-Linux-x86_64.AppImage | Experimental native Linux x86-64 |
| Condemned2-Russian.zip | Optional Russian menus and subtitles for both platforms |
| Condemned2-BloodierEdition-0.5.1-Source.zip | Development source and build instructions |
| SHA256SUMS.txt | Download checksums |

For a new installation, supply your own supported Xbox 360 ISO or complete extracted disc folder and matching title update. Choose **Prepare game**, then **Play**. To add Russian text, close the game and select **Russian / Русский → Download and install** in the launcher.

## Looking for a match?

Join the [Condemned community Discord](https://discord.gg/ygswhWuTu) to find players and arrange matches.
