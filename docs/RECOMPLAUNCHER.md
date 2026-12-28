# RecompLauncher integration

Windows and native Linux packages include a root [RecompLauncher](https://github.com/elripalda/RecompLauncher) manifest. The store listing and approval process are separate from the package.

## Easy Setup

Select a supported region-free Xbox 360 ISO or a complete extracted folder and the matching title update. The folder must include the original disc root with `default.xex`, the `Layer*.Arch*` files and `$systemupdate`. The picker checks title ID `534507EF`, the disc fingerprint and the update hash. Setup verifies the expected files, builds the game code and prepares shaders locally. It keeps the prepared copy for rebuilding after updates.

**Play** starts the game directly. The setup worker waits for the game to exit before reporting its exit code. This lets RecompLauncher finish session tracking and save backups after exit. Updates belong to RecompLauncher in managed sessions.

The game page exposes display, rendering, input and gameplay preferences, including Skip intro and Pause on focus loss. A controller hint can seed the first set of button prompts. Actual input and explicit prompt overrides take precedence. **Open setup logs** locates the build logs.

## Managed installations

RecompLauncher supplies `RECOMPLAUNCHER=1` and `RECOMPLAUNCHER_DATA`. Everything generated goes under that data directory, normally `recompdata` inside the program folder. Runtime files and the compiler stay in the package. The standalone launcher uses an existing local managed copy when no separate standalone game has been prepared. If both exist, it opens the standalone game. Launch the managed game from RecompLauncher.

- Prepared data goes under `assets/.installed`, with setup metadata and logs in `launcher`.
- Windows places settings, saves, compiled code and caches under `game` in the data directory. Linux uses the data directory directly.
- Backups include `hdd/hdd/Content`, `settings.toml`, `hdd/profile.bin`, `hdd/achievements.bin` and `hdd/stats.bin`. RexLiveless sign-in files, game archives and generated caches are excluded.
- For earlier versions that backed up the entire `hdd` tree, keep an independent copy before upgrading. To transfer progress manually, close the game first, then copy the five paths above to the corresponding locations after preparation. Keep backups of any files being replaced. Older whole-folder backups have a different layout.
- For the optional [Russian translation](INSTALL.md#russian-text-and-subtitles), open the Bloodier Edition launcher after Easy Setup. Choose **Russian / Русский**. Installing the pack does not require repeating disc preparation. English is restored by removing the pack.

## Entrypoints and packaging

- Windows uses the bundled Python with `support/payload/setup_backend.py --root=<install> --recomplauncher prepare` or `launch`.
- On Linux, the profile lists the versioned AppImage and the unpacked `linux/recomplauncher.sh` entry point. Use `prepare` or `launch` with the same managed data directory. Both paths set the bundled Python environment without loading GTK.
- Setup accepts `--game=<ISO-or-folder>` and `--tu=<path>` as individual arguments. Older `--iso` and `--game-folder` switches remain available. Quote each entire argument containing spaces. Progress uses UTF-8 `progress <0..1> <message>` lines. Errors return a nonzero exit code.
- For a custom managed data path, use the same environment and entrypoint with `install-russian`, `install-russian --pack=<ZIP>` or `remove-russian`. Without a ZIP argument, the installer requests the published pack and verifies its expected size and SHA-256.
- Windows ships the root `recomplauncher.json`. Linux uses `launcher/linux/recomplauncher.json` as its root manifest. The Windows and Linux profiles have distinct runtime layouts and graphics settings.

Native Linux remains experimental. See the [RecompLauncher developer guide](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md).
