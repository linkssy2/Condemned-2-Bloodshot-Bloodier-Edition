# Native Linux build

Version 0.4.9 is **experimental**. Achievement notifications include an animated badge and chime. The community multiplayer integration in this release is available on Windows only. Linux retains its existing multiplayer implementation.

Fixed an assault rifle aiming problem in Practice and Campaign. If a melee move left its zoom setting behind, the rifle could block your view with a red lens, even after a reload. Aiming now restores the scope on affected saves.

On Junk Barge, the keyboard movement prompt now fits below Activate Magnet. The mouse prompt replaces the controller trigger icon without covering the label.

**Mouse wheel walk speed (campaign)** is off by default. Enable it in **Options → Controls** and choose **Apply**. Scroll down to slow your keyboard movement or up to return to normal speed. Hold **Ctrl** to walk at the slowest pace or **Shift** to sprint. Release the key to resume your selected pace.

Linux runs the Direct3D 12 renderer through vkd3d and Vulkan. The graphics API selector is available only on Windows.

See the [0.4.9 release notes](../docs/RELEASE_NOTES_0.4.9.md) for changes and testing limits.

The Linux target runs the game as x86-64 ELF code. SDL3 supplies the window and input, FAudio supplies audio, and the existing renderer uses the native vkd3d Vulkan library. Wine and the Proton runtime are not needed.

## Portable setup

Run `BloodierEdition.sh` in the assembled Linux package. The package includes its Python/GTK launcher, runtime libraries, title-update helper, shader compiler and LLVM compiler. A compiler or Python installation on the target machine is not required.

Place your supported ISO or complete original extracted disc folder and matching title update in the package's `assets` folder, or select them in the launcher. Use **Choose game folder** for a disc root containing **default.xex**, `Layer*.Arch*` files and every expected manifest file, including **$systemupdate**. Preparation verifies and extracts or copies the disc, applies the update, compiles native game code, prepares translated shaders, then validates the completed installation. Keep the entire package together when moving it. Settings, saves, logs and caches remain beside the game.

Use **Condemned2-BloodierEdition-0.4.9-Linux-experimental.tar.gz**. Apply local packages manually. Public 0.4.1 also requires a manual package update because its updater rejects `recomplauncher.json` before replacing anything. Do not remove the file or disable validation. A 0.4.2 or newer launcher can offer **Install update** for compatible releases after publication.

Quit the game, close the launcher, and back up **hdd/** and **settings.toml**. Extract the archive's top-level folder **contents over the existing Linux installation**, replacing package files and preserving executable permissions, then run **Prepare game**. Do not nest the versioned folder or mirror/delete the existing installation. Leave saves, settings, **assets**, and installation state in place. Preparation verifies and reuses installed retail data, then rebuilds shaders and game code. Missing or corrupt installed data, or a changed source selection, requires your supported ISO or complete extracted disc folder and matching title update. Keep temporary space available for the download, backups and build output. Original source files and unknown user files remain untouched. If extraction was interrupted, repeat it with both applications closed. Preparation failures can be retried. See the [full upgrade guide](../docs/INSTALL.md#upgrading-to-049).

Shader preparation compiles the translated game shaders. Driver-specific graphics pipelines are also cached as the game encounters them; preparation cannot eliminate every first-use pipeline cost on a different GPU.

The current package baseline is Linux x86-64-v2, glibc 2.35 or newer, an updated GCC12-compatible C++ runtime (GLIBCXX_3.4.30, CXXABI_1.3.13 and GCC_4.2.0), a supported Vulkan driver, and an X11 or Wayland desktop. The system provides glibc, its loader, C++/unwind libraries, graphics drivers and the desktop session. Setup checks the native loader before importing files. Keeping the system C++ runtime prevents an older bundled library from overriding a newer graphics driver's requirements.

The package needs a filesystem supporting atomic no-replace renames, such as ext4. Setup and the game check this before installation or gameplay. WSL's Windows-mounted 9p filesystem failed that check in testing; it is suitable for storing/transferring the package, but use a native Linux filesystem to install and run it.

Steam Deck is a target. The launcher has been checked at 1280x800. Actual Deck graphics, controller integration, performance and suspend/resume still require hardware acceptance. The launcher supports keyboard navigation; Steam Input may provide keyboard/mouse navigation for it. Do not enable a forced Proton compatibility tool for this native package.

For Steam Deck transfer, extract the supplied `.tar.gz` in Desktop Mode into a writable folder on the Deck's internal Linux filesystem or an ext4-formatted card. Extracting the archive on Linux preserves executable permissions for the launcher and all bundled tools. Supply your ISO or complete extracted disc folder plus the matching title update, and run `BloodierEdition.sh` to prepare the game. Add that script as a non-Steam shortcut, set the shortcut's working directory to the package folder, and leave forced compatibility tools disabled. Keep the complete folder when moving it; a shortcut alone does not contain the game.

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
