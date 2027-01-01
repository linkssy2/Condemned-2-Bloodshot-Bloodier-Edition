# Native Linux launcher

## Run the AppImage

Mark the download executable and start it from a terminal or your file manager.

```sh
chmod +x Condemned2-BloodierEdition-0.5.3-Linux-x86_64.AppImage
./Condemned2-BloodierEdition-0.5.3-Linux-x86_64.AppImage
```

Without FUSE, append `--appimage-extract-and-run` to the command. The launcher keeps your game in `$XDG_DATA_HOME/Condemned2-BloodierEdition` or, by default, `~/.local/share/Condemned2-BloodierEdition`. Put your ISO and title update in the **assets** folder there or select them from another location. Once prepared, append `--play` to start the game directly. Under RecompLauncher the same AppImage handles setup and direct play in the manager's data folder.

### Install location

In the standalone launcher, select **Install location → Browse…** before preparing the game or later to switch installations. Select the mounted microSD card or another writable drive. Check the proposed **Condemned2-BloodierEdition** folder and available space, then select **Use folder**. To reuse an existing installation, browse directly to the folder containing its **assets** and **launcher** folders. **Choose game folder** selects original extracted disc files.

The launcher reopens at the selected location. Changing locations leaves the old installation and saves in place. On a new drive, prepare the game there. Use a native Linux filesystem such as ext4 with executable files enabled. Avoid symbolic links. If a drive is missing, reconnect it and select **Reconnect**, browse to another location, or select **Use default → Use folder** to return to internal storage.

The standalone launcher and `--play` remember your selection across AppImage replacements in `$XDG_CONFIG_HOME/Condemned2-BloodierEdition/location.json` (normally under `~/.config`). RecompLauncher manages its own location. An explicit `C2_DATA` overrides the saved choice for that launch. Both hide the picker.

The launcher starts with the Bloodier Edition cover and switches to the original game menu artwork when it finds your installation, an ISO or an extracted game folder in **assets**. You can also select a source elsewhere. Missing or damaged menu files leave the cover in place. **Prepare game** checks the complete disc and title update separately.

Version 0.5.3 is **experimental**. Achievement notifications include an animated badge and chime. The community multiplayer integration in this release is available on Windows only. Linux retains its existing multiplayer implementation.

PlayStation prompts now use the Options and Create symbols. Tutorial diagrams and trigger labels match PlayStation and Nintendo controllers. The opening brick hit no longer flashes back to gameplay during the whiteout.

In **Options → Graphics**, find **Skip intro** under **Cinematics** and **Pause on focus loss** under **Display**. Moving across menu items should also feel smoother.

**Mouse wheel walk speed (campaign)** is off by default. Enable it in **Options → Controls** and choose **Apply**. Scroll down to slow your keyboard movement or up to return to normal speed. Hold **Ctrl** to walk at the slowest pace or **Shift** to sprint. Release the key to resume your selected pace.

Linux runs the Direct3D 12 renderer through vkd3d and Vulkan. The graphics API selector is available only on Windows.

The fallback uses your original game data only when a sound request fails. It adds no new multiplayer items or actions.

In-game **Graphics > Quality > Ambient occlusion** offers Off, Low, Medium and High. **Graphics > Display** offers HDR, peak brightness and paper white with a 15-second Keep/Revert preview. AO and HDR default to **Off**. Native HDR needs a display path exposing the required FP16/scRGB Vulkan format and color space; unsupported output falls back to SDR. This capability path has not established HDR output on native Linux hardware.

This GTK 3 frontend uses the same verified setup backend as the Windows launcher. It never invokes Wine or Proton. Prepare and Play require the real native Linux runtime and preparation tools; missing files are reported by the backend before installation begins.

Use **Choose ISO** or **Choose game folder** to supply the supported disc contents, and select the matching title update separately. For a folder, select the complete disc root containing **default.xex**, `Layer*.Arch*` files and every expected manifest file, including **$systemupdate**. Setup verifies and copies the expected files into **assets/.installed** without modifying the originals. A patched executable or a previous prepared installation is not an original disc source.

Automatic source detection checks **assets** for an ISO, extracted files directly inside it, or an immediate child folder containing **default.xex**. If multiple sources are found, use the source chooser explicitly. The title update is still required; it can be placed in **assets** or selected from another location.

The packaged launcher includes CPython3.10, PyGObject, GTK3, GdkPixbuf/Pango/Fontconfig, icons and their dependency libraries. It requires a Linux x86-64 desktop with glibc2.35 or newer, system C++/unwind libraries providing GLIBCXX_3.4.30, CXXABI_1.3.13 and GCC_4.2.0, and the target's own graphics drivers. Updated GCC12 system runtimes meet those symbol requirements. The system C++ libraries are shared with the graphics driver; the package does not override them. Setup verifies the real native executable dependencies before importing sources, and Play checks again. No administrator installation is performed. PyCairo is not required. Dependency versions, source archive location and copyright notices are included under `licenses/linux-launcher/`.

Keep the portable folder on a filesystem that supports atomic no-replace renames; ext4 is recommended. Some WSL-mounted Windows drives reject that operation. Setup checks this before importing sources and reports the filesystem error instead of replacing files unsafely. The original ISO, extracted disc folder and title update may remain on another readable drive.

Running directly from source instead requires system Python3.10 or newer, PyGObject and GTK3 (Ubuntu/Debian: `python3-gi` and `gir1.2-gtk-3.0`). The source entrypoint uses these only when its bundled Python is absent.

## Upgrade an existing Linux installation

Close the game and launcher, and back up your installation. Saves live in **hdd/** and PC settings in **settings.toml**. If an earlier update was interrupted, finish its recovery with the old launcher first.

For an earlier Linux archive such as 0.4.9, download the new AppImage manually. Select the old installation folder under **Install location**. Alternatively, open a terminal inside the old folder containing `BloodierEdition.sh` and set `C2_DATA` to its absolute path each time you run the AppImage, for example with the AppImage saved in Downloads.

```sh
C2_DATA="$PWD" ~/Downloads/Condemned2-BloodierEdition-0.5.3-Linux-x86_64.AppImage
```

Keep **assets/**, **launcher/** (or **.launcher/**), **hdd/** and **settings.toml** together. Choose **Prepare game** to verify the installed data and rebuild the game code and shader cache. If setup cannot verify your copy, select the original ISO or complete extracted disc and matching title update. Keep your backup and the previous launcher until you have loaded a checkpoint. To revert, close everything, restore your backup and start the previous launcher.

Select **Check for updates**, then **View release** to download the new AppImage. This launcher checks GitHub and GitLab and selects a working release link. Older versions may check only one host. If the update is missing there, download the AppImage manually from the other host. Close the game and launcher, make the new file executable, and run it with the same data folder. RecompLauncher manages its own updates. Do not merge an unpacked AppImage into an older installation.

Diagnostic run is off whenever the launcher starts. Enable it before Play to record troubleshooting logs and allow frame captures for that launch; output goes under `launcher/diagnostics/`. It does not affect preparation or update checks, and the preference is not saved.

Earlier 0.4.2 checks covered clean installation from an extracted disc folder and a manual update from public 0.4.1 with native Linux tools under WSL on a Linux filesystem. Offline updater tests passed runtime replacement and cleanup while preserving installed data and save/settings test files. They did not exercise live release discovery or launcher restart.

The packaged Linux build loaded the Preston Hotel rooftop under WSL with Mesa 23.2.1 and 25.2.8 software Vulkan. Movement, camera controls and the flashlight worked. On Mesa 25.2.8, switching **Graphics > Quality > Flashlight shadows** on and off at 720p changed the pipe shadow while the flashlight stayed on.

Mesa 23.2.1 showed a translucent hand and an overly bright sleeve. We did not see this on Mesa 25.2.8. Earlier tests with different settings crashed or stalled. Hardware Vulkan, Linux audio and bandage fixes, physical controllers, HDR output and Steam Deck performance, audio and suspend/resume remain unverified.

To create an AppImage on Ubuntu 22.04, stage a native package with `python3 tools/package_launcher_linux.py --output NEW_FOLDER --build NATIVE_BUILD_FOLDER`. Run `python3 tools/package_appimage_linux.py --stage NEW_FOLDER --runtime-dir RUNTIME_FOLDER --output RELEASE_FOLDER` with squashfs-tools and the pinned AppImage runtime and license. The packager checks all installed files after extracting the image.

Tab/Shift+Tab and Enter operate native widgets; file selection uses the desktop's native picker. The interface fits 1280×800 and supports reduced motion. Direct controller polling is not implemented by this frontend; Steam Input may map a controller to keyboard/mouse. Actual Steam Deck runtime and controller acceptance remain separate checks.

The 1280×800 layout has offscreen GTK coverage. This does not establish Steam Deck GPU compatibility, performance, controller configuration or suspend/resume behavior; those require testing on the hardware.

Run `sh launcher/linux/check.sh` from the repository under a graphical GTK session (WSLg also works). Tests use offscreen windows and temporary worker fixtures; they do not start or control the game. Screenshots and animation proof are written under `evidence/linux-native-114/`.
### Russian text and subtitles

After preparation, close the game and select **Russian / Русский** in the launcher. Choose **Download and install** for the matching published pack, or **Install from local ZIP…** and select **Condemned2-Russian.zip** without unpacking it. The pack uses the Auto or English text slot. Enable subtitles under **Настройки → Управление → Субтитры** and apply. Select **Remove / Удалить** to restore English. The original audio stays unchanged.

