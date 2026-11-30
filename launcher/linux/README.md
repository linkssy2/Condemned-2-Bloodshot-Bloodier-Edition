# Native Linux launcher

Version 0.3.1 is experimental. This maintenance update includes save-list pagination, the empty-firearm HUD correction, cancelled XMA voice reuse fixes and opt-in performance summaries. It adds dialogue and investigation prompt fixes plus detected PlayStation and Nintendo Switch button artwork. It retains the launcher updater, optional XeGTAO ambient occlusion, experimental HDR settings and fullscreen-video cursor handling, alongside the 0.2 display-gamma, inline-prompt spacing, and controller menu-cursor fixes. Native builds and focused component checks passed; native Linux HDR output, broad GPU presentation, physical-controller, full-game, and Steam Deck testing remain outstanding.

In-game **Graphics > Quality > Ambient occlusion** offers Off, Low, Medium and High. **Graphics > Display** offers HDR, peak brightness and paper white with a 15-second Keep/Revert preview. AO and HDR default to **Off**. Native HDR needs a display path exposing the required FP16/scRGB Vulkan format and color space; unsupported output falls back to SDR. This capability path has not established HDR output on native Linux hardware.

This GTK 3 frontend uses the same verified setup backend as the Windows launcher. It never invokes Wine or Proton. Prepare and Play require the real native Linux runtime and preparation tools; missing files are reported by the backend before installation begins.

The packaged launcher includes CPython3.10, PyGObject, GTK3, GdkPixbuf/Pango/Fontconfig, icons and their dependency libraries. It requires a Linux x86-64 desktop with glibc2.35 or newer, system C++/unwind libraries providing GLIBCXX_3.4.30, CXXABI_1.3.13 and GCC_4.2.0, and the target's own graphics drivers. Updated GCC12 system runtimes meet those symbol requirements. The system C++ libraries are shared with the graphics driver; the package does not override them. Setup verifies the real native executable dependencies before importing sources, and Play checks again. No administrator installation is performed. PyCairo is not required. Dependency versions, source archive location and copyright notices are included under `licenses/linux-launcher/`.

Keep the portable folder on a filesystem that supports atomic no-replace renames; ext4 is recommended. Some WSL-mounted Windows drives reject that operation. Setup checks this before importing sources and reports the filesystem error instead of replacing files unsafely. The original ISO/title update may remain on another readable drive.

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

Saves and checkpoint history are in **hdd/** at the package root; PC settings and bindings are in **settings.toml** beside it. To update, quit the game and close the launcher, then back up both. Extract the Linux archive's top-level folder **contents over the existing installation**, replacing package files and preserving executable permissions. Do not nest the versioned folder. Leave **assets**, installation state, saves, and settings in place, then choose **Prepare game** in the updated launcher.

Preparation needs temporary space for the new data. After verification and activation, setup removes superseded installer-owned game-data folders; the original ISO/title update and unknown user files stay in place. No second full installation or save transfer is required. If extraction was interrupted, close both applications and extract the package again. Resolve preparation errors and use **Try again**; manual package replacement is not automatically rolled back. Keep your save/settings backup until your checkpoint loads.

Check for updates is optional and runs only when selected. When a newer release includes a verified Linux package, **Install update** downloads and checks it, then closes and reopens the launcher to prepare the updated game in the same folder. **View release** opens the release page. Nothing is installed until you choose Install update; close the game first and keep a backup of **hdd/** and **settings.toml**. Your source **assets/**, saves, settings and unrelated files stay in place.

You can cancel the download before the restart handoff. Failed downloads leave the existing game available; an interrupted file replacement is recovered before the launcher opens again. Keep the recovery files in **launcher/update/** until recovery finishes. For a runtime update, preparation verifies and reuses installed retail data in place, then rebuilds derived shaders and game code. Missing or corrupt installed data, or a changed source selection, requires the original ISO and title update. Keep temporary space available for the download, backups and build output. A 0.1 or 0.2 launcher that only offers **View release** needs a manual same-folder upgrade to 0.2.1 once to gain **Install update** for later compatible releases. Project licensing and presentation-art credits are included under `licenses/`.

Diagnostic run is off whenever the launcher starts. Enable it before Play to record troubleshooting logs and allow frame captures for that launch; output goes under `launcher/diagnostics/`. It does not affect preparation or update checks, and the preference is not saved.

On the Ubuntu22.04 build host, `python3 tools/package_launcher_linux.py --output NEW_FOLDER --build NATIVE_BUILD_FOLDER` assembles the launcher and invokes the native runtime/compiler stager. It refuses existing nonempty output. Without `--build` it creates a launcher-only diagnostic package that correctly refuses to prepare or play until native runtime files exist.

Tab/Shift+Tab and Enter operate native widgets; file selection uses the desktop's native picker. The interface fits 1280×800 and supports reduced motion. Direct controller polling is not implemented by this frontend; Steam Input may map a controller to keyboard/mouse. Actual Steam Deck runtime and controller acceptance remain separate checks.

The 1280×800 layout has offscreen GTK coverage. This does not establish Steam Deck GPU compatibility, performance, controller configuration or suspend/resume behavior; those require testing on the hardware.

Run `sh launcher/linux/check.sh` from the repository under a graphical GTK session (WSLg also works). Tests use offscreen windows and temporary worker fixtures; they do not start or control the game. Screenshots and animation proof are written under `evidence/linux-native-114/`.
