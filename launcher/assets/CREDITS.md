# Launcher cover

`cover-bloodshot.jpg` is the original North American Xbox 360 cover for Condemned 2: Bloodshot (SEGA / Monolith).

Source: https://gamesdb.launchbox-app.com/games/images/11671-condemned-2-bloodshot

Public image: https://images.launchbox-app.com/3c1ff837-8c46-4a3e-a4e0-789a93b12477.jpg

Retrieved 2026-11-28 UTC. Dimensions: 1215 × 1720.
SHA-256: `ccf4544ad88a06e7a3c8a9ab1f519b1498194568b08d5142d7978aa59b8f66fd`.

`cover-bloodier.png` is the launcher derivative, edited with the built-in image tool at the user's request.
Edit prompt: remove the Xbox 360/LIVE header and NTSC tag, ESRB rating and text, and SEGA logo; reconstruct the distressed background while preserving the original eye, peephole, blood spots and scratched title. No replacement branding. The original source remains unchanged.

`cover-bloodier-title.png` is the final cover used by the launcher. A second built-in image edit integrates the exact words `BLOODIER EDITION` into the existing title as a third line, matching its jagged, hand-scratched ivory lettering and blood-red weathering. The title is baked into the bitmap; the launcher adds no separate hero-title text overlay.

SHA-256: `d6f380c703a3c63a66ea972491e87999010fd84e8c94dd8f7b660d1db8f6e35f`.

The experimental transparent title cutout was rejected during visual review and is not embedded. Original artwork belongs to its rights holders.

## Native menu presentation

The cover and its existing decorative elements are the fallback. For the native layout, `title_art.py` and `menu_textures.py` read verified portions of the player's `Layer01.Arch02` directly from the installed copy, extracted disc or ISO. The launcher assembles the four original background tiles and decodes the menu underline, blood selection, splatter and bullseye in memory. No disc artwork cache is written. The game keeps its own menu logic.

`native-menu/*.png` contains the original menu background, overlay tiles, blood selection strokes, bullseye and title images extracted from the user's local `common.bndl` and `shell.bndl` interface assets. The launcher uses these to match the game's menu presentation. The original Miramonte Pro fonts are loaded privately from the package's `fonts` folder. Source names, offsets and image hashes are retained in the project's `evidence/windows-launcher-113/native-menu-assets.json`.

`resources/condemned2.ico` uses the native `mc_bullseye_final.png` target, preserving its transparency. It contains 16, 20, 24, 32, 40, 48, 64, 128 and 256 pixel images for the launcher and game executable, window and taskbar icons.
