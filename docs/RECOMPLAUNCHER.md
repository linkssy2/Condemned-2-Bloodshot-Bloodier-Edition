# RecompLauncher integration

Version 0.4.2 packages include a root `recomplauncher.json` for [RecompLauncher](https://github.com/elripalda/RecompLauncher). This does not register the project in its catalog. Existing public 0.4.1 installations need the [manual package update](INSTALL.md#upgrading-to-042) because their standalone updater rejects this new metadata file.

Choose your own supported Xbox 360 ISO and title update in RecompLauncher. Setup uses the same disc-content and title-update validation, game-code compiler and shader preparation as the standalone launcher. No playable game data is included.

You can also prepare a [complete extracted disc folder](INSTALL.md#using-an-extracted-disc-folder) with **Choose game folder** in the standalone launcher, or pass **`--game-folder`** to the headless entrypoint below. The disc root must contain **default.xex**, `Layer*.Arch*` files and all expected manifest files, including **$systemupdate**. The matching title update is still required. Setup verifies and copies the expected files into **assets/.installed** without modifying the original folder. RecompLauncher's packaged input picker remains an ISO picker; folder import uses the standalone chooser, automatic detection, or the headless argument.

RecompLauncher starts the game directly after setup. The headless process waits until the game exits and returns its exit code, so session tracking and save backups happen after the game closes. Diagnostics remain off. Updates are handled by RecompLauncher when `RECOMPLAUNCHER=1`; the standalone updater remains available outside managed sessions.

## Portable files

Windows keeps game settings in `game/settings.toml` and saves, save history and RexLiveless data under `game/hdd`. Linux uses `settings.toml` and `hdd` beside the runtime. The platform manifests declare these locations for backups and expose FPS limit, VSync, HDR and CACAO settings. Other settings remain available in-game. Existing settings are not replaced by a bundled preset.

Both platforms keep verified prepared game data under `assets/.installed`. Setup preserves the source metadata and can reuse that managed copy after runtime updates, even if the original extracted folder is no longer available. If no replacement inputs are supplied and the current build verifies successfully, setup exits immediately as already built. Explicitly selected different inputs still undergo validation. Keep the portable folder together when moving it.

With no selected disc source, automatic detection checks an ISO in `assets`, extracted files directly in `assets`, or an immediate child folder containing `default.xex`. Multiple possible sources require an explicit selection. Repairing missing or corrupt installed data requires your supported ISO or complete extracted folder and the matching title update.

## Entrypoints and packaging

- Windows invokes the bundled Python with `support/payload/setup_backend.py --root=<install> --recomplauncher prepare` or `launch`.
- Linux invokes `linux/recomplauncher.sh prepare` or `launch`. This sets the bundled Python environment without loading GTK.
- Setup accepts either `--iso=<path>` or `--game-folder=<path>`, plus `--tu=<path>`, as individual arguments. `--iso` and `--game-folder` are mutually exclusive. Quote complete arguments containing spaces. It prints UTF-8 `progress <0..1> <message>` lines and returns nonzero on failure.
- `tools/package_launcher.py` ships the root Windows manifest. `tools/package_launcher_linux.py` ships the Linux variant as the package root manifest and installs the executable shell entrypoint. The source archive includes both.
- Linux remains experimental. Manifest/schema tests and Linux headless regression checks do not establish full RecompLauncher desktop, Proton or cloud-sync acceptance.

Protocol reference: [RecompLauncher developer documentation](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md).
