# Native Linux launcher

Version 0.4.9 is **experimental**. Achievement notifications include an animated badge and chime. The community multiplayer integration in this release is available on Windows only. Linux retains its existing multiplayer implementation.

Fixed an assault rifle aiming problem in Practice and Campaign. If a melee move left its zoom setting behind, the rifle could block your view with a red lens, even after a reload. Aiming now restores the scope on affected saves.

On Junk Barge, the keyboard movement prompt now fits below Activate Magnet. The mouse prompt replaces the controller trigger icon without covering the label.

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

Portable layout:

```
BloodierEdition.sh
linux/launcher.py
linux/bootstrap.py
linux/assets/{cover-bloodier-title,menu-background,menu-brush,menu-spiral}.png
fonts/{MiramontePro,MiramonteProBold}.ttf
payload/setup_backend.py
payload/python/...
payload/gtk/...
```

In an assembled portable folder, run `./BloodierEdition.sh`; keep its executable permission. When assembling manually from source, copy that entrypoint from this folder to the package root first. The game, native tools and source `assets/` folder follow the backend's package contract. Source imports, validation, cancellation, recovery and launch eligibility belong to that backend. Worker output is bounded and logs remain in `launcher/`; older `.launcher/` folders remain supported. Cancellation can terminate only the worker's newly created process session.

**Use a manual package update for locally supplied 0.4.9 packages and when upgrading from public 0.4.1.** The public 0.4.1 updater rejects `recomplauncher.json` before replacing anything. Do not remove that file or disable validation. Earlier versions can use the same manual steps. A 0.4.2 or newer launcher supports compatible published updates. It does not discover local build packages.

Saves and checkpoint history are in **hdd/** at the package root; PC settings and bindings are in **settings.toml** beside it. To update, quit the game and close the launcher, then back up both. Merge the Linux 0.4.9 archive's top-level folder **contents over the existing installation**, replacing package files and preserving executable permissions. Do not nest the versioned folder or mirror/delete the old folder. Leave **assets**, **launcher** installation state, saves, and settings in place, then choose **Prepare game** in the updated launcher.

Preparation needs temporary space for the new data. After verification and activation, setup removes superseded installer-owned game-data folders; the original ISO/title update and unknown user files stay in place. No second full installation or save transfer is required. If extraction was interrupted, close both applications and extract the package again. Resolve preparation errors and use **Try again**; manual package replacement is not automatically rolled back. Keep your save/settings backup until your checkpoint loads.

**Check for updates** remains optional and runs only when selected. When a later compatible release includes a verified Linux package, **Install update** downloads and checks it, then closes and reopens the launcher to prepare the updated game in the same folder. **View release** opens the release page. Nothing is installed until you choose Install update; close the game first and keep a backup of **hdd/** and **settings.toml**. Your source **assets/**, saves, settings and unrelated files stay in place.

You can cancel the download before the restart handoff. Failed downloads leave the existing game available; an interrupted file replacement is recovered before the launcher opens again. Keep the recovery files in **launcher/update/** until recovery finishes. For a runtime update, preparation verifies and reuses installed retail data in place, then rebuilds derived shaders and game code. Imported-folder installations and their source metadata remain recognized even if the original folder is no longer available. Missing or corrupt installed data, or a changed source selection, requires the original ISO or complete extracted disc folder plus the matching title update. Keep temporary space available for the download, backups and build output. A 0.1 or 0.2 launcher that only offers **View release** can use the manual same-folder upgrade to 0.4.9 above to gain **Install update** for later compatible releases. Project licensing and presentation-art credits are included under `licenses/`.

Diagnostic run is off whenever the launcher starts. Enable it before Play to record troubleshooting logs and allow frame captures for that launch; output goes under `launcher/diagnostics/`. It does not affect preparation or update checks, and the preference is not saved.

Earlier 0.4.2 checks covered clean installation from an extracted disc folder and a manual update from public 0.4.1 with native Linux tools under WSL on a Linux filesystem. Offline updater tests passed runtime replacement and cleanup while preserving installed data and save/settings test files. They did not exercise live release discovery or launcher restart.

The packaged Linux build loaded the Preston Hotel rooftop under WSL with Mesa 23.2.1 and 25.2.8 software Vulkan. Movement, camera controls and the flashlight worked. On Mesa 25.2.8, switching **Graphics > Quality > Flashlight shadows** on and off at 720p changed the pipe shadow while the flashlight stayed on.

Mesa 23.2.1 showed a translucent hand and an overly bright sleeve. We did not see this on Mesa 25.2.8. Earlier tests with different settings crashed or stalled. Hardware Vulkan, Linux audio and bandage fixes, physical controllers, HDR output and Steam Deck performance, audio and suspend/resume remain unverified.

On the Ubuntu22.04 build host, `python3 tools/package_launcher_linux.py --output NEW_FOLDER --build NATIVE_BUILD_FOLDER` assembles the launcher and invokes the native runtime/compiler stager. It refuses existing nonempty output. Without `--build` it creates a launcher-only diagnostic package that correctly refuses to prepare or play until native runtime files exist.

Tab/Shift+Tab and Enter operate native widgets; file selection uses the desktop's native picker. The interface fits 1280×800 and supports reduced motion. Direct controller polling is not implemented by this frontend; Steam Input may map a controller to keyboard/mouse. Actual Steam Deck runtime and controller acceptance remain separate checks.

The 1280×800 layout has offscreen GTK coverage. This does not establish Steam Deck GPU compatibility, performance, controller configuration or suspend/resume behavior; those require testing on the hardware.

Run `sh launcher/linux/check.sh` from the repository under a graphical GTK session (WSLg also works). Tests use offscreen windows and temporary worker fixtures; they do not start or control the game. Screenshots and animation proof are written under `evidence/linux-native-114/`.
