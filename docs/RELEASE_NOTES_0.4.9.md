# Bloodier Edition 0.4.9

## Assault rifle scope and magnet controls

Fixed an assault rifle aiming problem in Practice and Campaign. If a melee move left its zoom setting behind, the rifle could block your view with a red lens, even after a reload. Aiming now restores the scope on affected saves.

On Junk Barge, the keyboard movement prompt now fits below Activate Magnet. The mouse prompt replaces the controller trigger icon without covering the label.

Thanks to the player who reported both issues.

## Windows setup under Wine and Proton

The Windows launcher now recognizes verified Wine mount points above the game folder and can read your ISO when Wine or Proton returns Windows error 120. If the old launcher rejects your installation path, apply the ZIP manually and choose **Prepare game**.

Thanks to [Darmemos](https://github.com/Darmemos) for the Wine and Proton setup fixes in [PR #22](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/pull/22).

## Updating from 0.4.8

Back up your saves and settings, then close the game. Once the patch is published, use **Check for updates → Install update** in the launcher. For a local package, close the launcher and merge the contents of the new package into your existing installation. Open the updated launcher and choose **Prepare game** to rebuild the game code from your installed files.

## Downloads

| Package | Use |
| --- | --- |
| Condemned2-BloodierEdition-0.4.9-Windows.zip | Windows x64 |
| Condemned2-BloodierEdition-0.4.9-Linux-experimental.tar.gz | Experimental native Linux x86-64 with Vulkan |
| Condemned2-BloodierEdition-0.4.9-Source.zip | Source and build instructions |

Use **SHA256SUMS.txt** to verify your download. For a fresh installation, extract the full package to a writable folder. Supply your own supported Xbox 360 disc image or complete extracted disc folder and matching title update, then choose **Prepare game** and **Play**.

## Looking for a match?

Join the [Condemned community Discord](https://discord.gg/ygswhWuTu) to find other players and arrange online matches.
