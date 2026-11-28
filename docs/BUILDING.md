# Building from source

[Project home](../README.md) · [Player installation](INSTALL.md)

Players should use the release package. Its launcher carries the tools required to prepare the game; a development toolchain is not needed for installation.

This checkout uses the local, modified **sdk** tree derived from [TGP482's Xbox360XEXRecomp](https://github.com/TGP482/Xbox360XEXRecomp). Keep that tree with the project rather than substituting an arbitrary upstream revision.

## Game inputs

Building and running requires your own supported game files. The normalized executable expected by this project is:

| Field | Value |
| --- | --- |
| Title ID | `534507EF` |
| Updated version | `0x201` |
| Executable | `assets/default.xex` |
| SHA-256 | `89471c4a46b2efc94e7a8d5c8995cb1e6a821079f2810b642a4a27c11e880afc` |

The executable alone is not sufficient to play; the companion game content is also required. See the [title-update tooling](../tools/title_update/README.md) for the preparation workflow. Game inputs, extracted content, generated guest code, personal saves, and shader caches are not supplied in the public source export.

## Windows toolchain

Use a Windows x64 development environment with:

- Visual Studio C++ Build Tools and a Windows SDK.
- MSVC-target Clang with C++20 support.
- CMake 3.25 or newer, Ninja, and Git.

The runtime targets an x86-64-v2 CPU and Direct3D 12. The project includes **build.bat** for locating the toolchain and configuring the release build. After supplying the supported game inputs, run it from the project root:

```bat
build.bat
```

From an already configured developer command prompt, the underlying CMake steps are:

```bat
cmake --preset release
cmake --build out/build/release
```

First configuration can fetch dependencies when local overrides are not supplied, so it requires network access. First-time guest-code generation and compilation can take substantially longer than an incremental build.

**tools/build_native.cmd** is the existing workspace build helper. It points at local **.deps** FFmpeg and toml++ installations that are not part of the source export; it is not a clean-checkout bootstrap command.

Development builds and focused checks have been run in the project workspace. That evidence does not by itself establish that an untouched public checkout builds on a fresh machine.

## Focused checks

Use the checks relevant to the files you change, for example:

```bat
tools\verify_keyboard_input.cmd
tools\verify_native_input.cmd
tools\verify_native_menu.cmd
tools\verify_native_menu_mouse.cmd
tools\verify_settings_menu.cmd
tools\verify_settings_persistence.cmd
tools\verify_native_prompts.cmd
```

These cover host behavior and bounded native contracts. A passing fixture is not proof of a complete live gameplay path. Keep compiler output and exit codes, then test the affected behavior in a separate installation with backed-up saves.

Do not include original game files, generated guest code, caches, saves, or local configuration in a source contribution or release archive.

## Native Linux

The Linux build has additional native dependencies and a separate packaging path. Use the [Linux build and validation notes](../linux/README.md) and [Linux launcher documentation](../launcher/linux/README.md). Treat Linux and Steam Deck acceptance separately from Windows validation.
