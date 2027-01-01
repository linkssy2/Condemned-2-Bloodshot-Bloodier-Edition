# Native Linux build

Version 0.5.3 is **experimental**. Achievement notifications include an animated badge and chime. The community multiplayer integration in this release is available on Windows only. Linux retains its existing multiplayer implementation.

PlayStation prompts now use the Options and Create symbols. Tutorial diagrams and trigger labels match PlayStation and Nintendo controllers. The opening brick hit no longer flashes back to gameplay during the whiteout.

In **Options → Graphics**, find **Skip intro** under **Cinematics** and **Pause on focus loss** under **Display**. Moving across menu items should also feel smoother.

**Mouse wheel walk speed (campaign)** is off by default. Enable it in **Options → Controls** and choose **Apply**. Scroll down to slow your keyboard movement or up to return to normal speed. Hold **Ctrl** to walk at the slowest pace or **Shift** to sprint. Release the key to resume your selected pace.

Linux runs the Direct3D 12 renderer through vkd3d and Vulkan. The graphics API selector is available only on Windows.

See the [0.5.3 release notes](../docs/RELEASE_NOTES_0.5.3.md) for changes and testing limits.

The Linux target runs the game as x86-64 ELF code. SDL3 supplies the window and input, FAudio supplies audio, and the existing renderer uses the native vkd3d Vulkan library. Wine and the Proton runtime are not needed.

## Portable setup

Download **Condemned2-BloodierEdition-0.5.3-Linux-x86_64.AppImage**, make it executable and start it from a native Linux filesystem. The AppImage includes the launcher, runtime libraries, title-update helper, shader compiler and LLVM compiler. For a machine without FUSE, use the runtime’s `--appimage-extract-and-run` option.

The default writable directory is `$XDG_DATA_HOME/Condemned2-BloodierEdition` or `~/.local/share/Condemned2-BloodierEdition`. Before setup, use [Install location](../docs/INSTALL.md#linux-install-location) in the standalone launcher to select another drive or an existing installation. Select your supported ISO or original extracted disc folder and matching title update in the launcher, or place them in the writable directory’s **assets** folder. Choose **Prepare game**. See [installation and saves](../docs/INSTALL.md#experimental-native-linux) for details.

Select **Check for updates** and then **View release**. Starting with 0.5.3, the standalone launcher checks GitHub and GitLab and selects a working release link. Version 0.5.2 checks only [GitLab](https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/releases). Older versions check [GitHub](https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases). If the release is missing on one host, download the AppImage manually from the other. Close the game and launcher before replacing the AppImage. Keep the same data folder.

**Upgrading from 0.4.9** — Back up the old installation, including **hdd/** and **settings.toml**. After closing the old launcher, open a terminal in its directory and run the following command. Supply the same data path on subsequent launches.

```sh
C2_DATA="$PWD" ~/Downloads/Condemned2-BloodierEdition-0.5.3-Linux-x86_64.AppImage
```

Choose **Prepare game** to verify your installed files and rebuild game code and shaders. Keep the backup until you have loaded a checkpoint successfully. RecompLauncher uses its own managed data folder.

Shader preparation compiles the translated game shaders. Driver-specific graphics pipelines are also cached as the game encounters them; preparation cannot eliminate every first-use pipeline cost on a different GPU.

The current package baseline is Linux x86-64-v2, glibc 2.35 or newer, an updated GCC12-compatible C++ runtime (GLIBCXX_3.4.30, CXXABI_1.3.13 and GCC_4.2.0), a supported Vulkan driver, and an X11 or Wayland desktop. The system provides glibc, its loader, C++/unwind libraries, graphics drivers and the desktop session. Setup checks the native loader before importing files. Keeping the system C++ runtime prevents an older bundled library from overriding a newer graphics driver's requirements.

The package needs a filesystem supporting atomic no-replace renames, such as ext4. Setup and the game check this before installation or gameplay. WSL's Windows-mounted 9p filesystem failed that check in testing; it is suitable for storing/transferring the package, but use a native Linux filesystem to install and run it.

Steam Deck is a target. The launcher has been checked at 1280x800. Actual Deck graphics, controller integration, performance and suspend/resume still require hardware acceptance. The launcher supports keyboard navigation; Steam Input may provide keyboard/mouse navigation for it. Do not enable a forced Proton compatibility tool for this native package.

For Steam Deck testing, use Desktop Mode, mark the AppImage executable, and add it as a non-Steam shortcut. Use a native Linux filesystem and leave forced Proton compatibility disabled.

## Development build

The development build uses Clang/LLD22, CMake3.22 or newer, Ninja, Python3, OpenSSL, libpng, FAudio and the SDL3 build dependencies. The pinned source/dependency locations are recorded in `CMakeLists.txt` and the component proofs under `evidence/linux-native-114`:

- SDL3 release3.4.16 and ImGui1.91.0 source trees under `out/build/release/_deps` (these contain source code, not Windows binaries).
- toml++3.4.0 under `.deps/tomlplusplus`.
- Native vkd3d-proton3.0.1, DXC1.8.2505.1 and FFmpeg8.1.3 under `.deps/native-linux`.
- The supported updated executable at `assets/default.xex` for host export generation.

### Dependency bootstrap

The source archive excludes dependency trees, compiled libraries, and game files. `tools/build_linux.sh` expects the dependencies below to exist; it does not download or install them. The commands reconstruct the documented dependency layout, but a clean-machine bootstrap has not been rerun for 0.3. The current build used the existing verified Ubuntu22.04 environment.

Install Clang22 and LLD22 from the [official LLVM repository](https://apt.llvm.org/) for your distribution. On Ubuntu22.04, the remaining development/package prerequisites are:

```sh
sudo apt-get install build-essential cmake ninja-build pkg-config git curl xz-utils \
  python3 python3-venv python3-gi gir1.2-gtk-3.0 patchelf \
  libssl-dev libpng-dev libfaudio-dev libvulkan-dev libx11-dev libx11-xcb-dev \
  libxcb1-dev libwayland-dev libxrandr-dev libxinerama-dev libxcursor-dev \
  libxi-dev libxfixes-dev libxkbcommon-dev libasound2-dev libpulse-dev libudev-dev \
  glslang-tools mingw-w64-tools
mkdir -p out/build/release/_deps .deps/native-linux
git clone --depth 1 --branch release-3.4.16 https://github.com/libsdl-org/SDL.git out/build/release/_deps/sdl3-src
git clone --depth 1 --branch v1.91.0 https://github.com/ocornut/imgui.git out/build/release/_deps/imgui-src
git clone --depth 1 --branch v3.4.0 https://github.com/marzer/tomlplusplus.git .deps/tomlplusplus
git clone --depth 1 --branch v3.0.1 --recurse-submodules https://github.com/HansKristian-Work/vkd3d-proton.git .deps/native-linux/vkd3d-proton-3.0.1
python3 tools/prepare_vkd3d_linux.py --source .deps/native-linux/vkd3d-proton-3.0.1
python3 -m venv .deps/native-linux/build-venv
.deps/native-linux/build-venv/bin/pip install meson==1.8.5
printf '[binaries]\nwidl = '\''/usr/bin/x86_64-w64-mingw32-widl'\''\n' > .deps/native-linux/widl.ini
.deps/native-linux/build-venv/bin/meson setup \
  .deps/native-linux/vkd3d-proton-3.0.1/build-native .deps/native-linux/vkd3d-proton-3.0.1 \
  --native-file .deps/native-linux/widl.ini --buildtype release \
  --prefix "$PWD/.deps/native-linux/vkd3d-3.0.1-install" -Denable_extras=false
ninja -C .deps/native-linux/vkd3d-proton-3.0.1/build-native
ninja -C .deps/native-linux/vkd3d-proton-3.0.1/build-native install
```

The verified vkd3d commit is `3b10bd7a7ec6a7347e616cf8bea59333afec2255`. Obtain `linux_dxc_2025_07_14.x86_64.tar.gz` from the [official DXC 1.8.2505.1 release](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.8.2505.1), place it under `.deps/native-linux`, then verify and extract it:

```sh
printf '%s  %s\n' f2213da1fc99dc8778c8823078e16ba97c7f80f86a1d4520ab1adf4b462bc48c \
  .deps/native-linux/linux_dxc_2025_07_14.x86_64.tar.gz | sha256sum -c -
mkdir -p .deps/native-linux/dxc-1.8.2505.1
tar -xf .deps/native-linux/linux_dxc_2025_07_14.x86_64.tar.gz -C .deps/native-linux/dxc-1.8.2505.1
PATH="/usr/lib/llvm-22/bin:$PATH" bash tools/build_linux_ffmpeg.sh
```

The FFmpeg helper verifies the pinned8.1.3 archive before compiling its minimal XMA2 decoder. Keep the dependencies' licenses; the packaging tools copy them and fail if required notices are missing. Supply your own supported updated `assets/default.xex` before building. It is excluded from the source archive and public runtime package.

From the repository root on Linux:

```sh
bash tools/build_linux.sh --target Condemned2 Condemned2ShaderPrep apply-title-update xex_recomp
```

Use `C2_BUILD_DIR` to choose a different build directory. The normal package setup compiles `Condemned2.so` from the user's validated executable; it is not shipped as a runtime payload. Developers can explicitly build the `Condemned2_code` target for isolated testing.

The native runtime, compiler and launcher can be assembled into a new empty directory:

```sh
python3 tools/package_launcher_linux.py --build out/build/linux-native --output out/portable/Condemned2-Linux
```

Packaging uses the verified Ubuntu22.04 development environment and retains dependency licenses and hash manifests. It refuses to overwrite an existing package or user data. See `launcher/linux/README.md` for frontend-only development and tests.

## Validation boundaries

The packaged Linux build loaded the Preston Hotel rooftop under WSL with Mesa 23.2.1 and 25.2.8 software Vulkan. Movement, camera controls and the flashlight worked. On Mesa 25.2.8, switching **Graphics > Quality > Flashlight shadows** on and off at 720p changed the pipe shadow while the flashlight stayed on.

Mesa 23.2.1 showed a translucent hand and an overly bright sleeve. We did not see this on Mesa 25.2.8. Earlier tests with different settings crashed or stalled. Hardware Vulkan, Linux audio and bandage fixes, physical controllers, HDR output and Steam Deck performance, audio and suspend/resume remain unverified. These CPU tests cover one campaign checkpoint. Earlier 0.4.2 checks covered an extracted-folder installation, manual upgrade and offline updater recovery. Live release discovery and restart remain unverified.

Native component tests and actual WSLg game startup are separate from Steam Deck acceptance. Raw logs, exit codes, source hashes, rendering readbacks, installer checks and limitations are retained under `evidence/linux-native-114`. The native build keeps SDL3's static symbols private while exporting guest host functions; this prevents FAudio's SDL2 dependency from binding to incompatible SDL3 functions. Keep that link isolation when changing build settings.

Version 0.1 validation compiled the native host, shader preparer, updater, recompiler, and full native game module. Six offline CTest suites, 57 hidden-window SDL input checks, the ELF preparation/loader fixture, and 19 offscreen GTK/process checks passed. The final packaged launcher also passed checks with its bundled dependencies after relocation. These checks did not launch the game or test a physical controller, GPU, audio endpoint, or suspend/resume. That version's launcher update check only opened the release page. Launchers from 0.2.1 onward also offer an explicit **Install update** action; checking alone never installs anything. Diagnostic run starts unchecked and applies only to Play; its choice is not saved.

For 0.2, the native runtime and shader-preparation targets rebuilt successfully. The updated input checks passed 74 assertions using a real SDL library with a hidden dummy window. Production gamma hook, LUT, and queue checks passed 3,087 assertions for each configured and fallback variant. These are component checks, not a Linux GPU rendering test or physical-controller acceptance. The live corrected-gamma verification was performed on Windows; an original-console display calibration remains outstanding.

For 0.3, the native runtime rebuilt with the investigation and controller-family changes. Focused Linux input checks and real SDL virtual-controller polling passed, alongside shared prompt and controller-artwork checks. These checks do not establish physical PlayStation/Switch controller acceptance or coverage of every dialogue in the campaign. See the [0.3 release notes](../docs/RELEASE_NOTES_0.3.md) for the shared changes and limits.

## Packaging the AppImage

Use `tools/package_appimage_linux.py --stage <assembled-linux-folder> --runtime-dir <pinned-runtime-folder> --output <output-folder>` on Linux. The script checks the package manifest, executable modes, type-2 runtime and license hashes and verifies the finished image after extraction. The runtime folder must contain `runtime-x86_64` and `appimage-license.txt`. Keep staging archives private.

Keep the ImGui checkout from the build instructions in place. The launcher needs `out/build/release/_deps/imgui-src/misc/fonts/Roboto-Medium.ttf` to display Cyrillic before a language pack is installed. The packager checks the font and `tools/russian/Roboto-LICENSE.txt` against `launcher/russian_manifest.json` and includes both in the AppImage.
